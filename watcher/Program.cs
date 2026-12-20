using System.Security.Cryptography;
using System.Text.Json;
using Windows.Media.Control;
using Windows.Storage.Streams;

namespace MusicWatcher;

// Protocol (stdout, one JSON per line):
//   {"type":"sessions","sessions":[{id,app,title,artist,album,playing,cover,pos,dur,upd}, ...]}
// id    - AUMID of the app that owns the media session (stable, used for the "only this app" filter)
// cover - file name inside the cover directory (first CLI argument), "" if none
// pos/dur - milliseconds, upd - unix ms at which the player reported pos
// stdin: only watched for EOF (OBS closed -> exit)

internal sealed class Tracked
{
    public required GlobalSystemMediaTransportControlsSession Session;
    public string Id = "";
    public string Title = "", Artist = "", Album = "";
    public string TrackKey = "";
    public string Cover = "";
    public int CoverGen;
    public bool CoverBusy;
    public volatile bool Alive = true;
}

internal static class Program
{
    static GlobalSystemMediaTransportControlsSessionManager mgr = null!;
    static readonly object gate = new();
    static readonly List<Tracked> list = new();
    static readonly object outLock = new();
    static readonly Stream stdout = Console.OpenStandardOutput();
    static readonly TaskCompletionSource exit = new();
    static readonly int[] CoverDelays = { 150, 300, 500, 800, 1200, 2000, 3000 };

    static string coverDir = "";
    static string lastJson = "";
    static int kickPending;

    static async Task<int> Main(string[] args)
    {
        coverDir = args.Length > 0 ? args[0] : Path.Combine(Path.GetTempPath(), "windows-music-covers");
        Directory.CreateDirectory(coverDir);
        CleanOldCovers();

        try { mgr = await GlobalSystemMediaTransportControlsSessionManager.RequestAsync(); }
        catch (Exception e) { Console.Error.WriteLine("GSMTC unavailable: " + e.Message); return 1; }

        mgr.SessionsChanged += (_, _) => Resync();
        Resync();

        _ = Task.Run(() =>
        {
            try { while (Console.In.ReadLine() != null) { } } catch { }
            exit.TrySetResult();
        });

        // Players report position rarely; a slow tick keeps the snapshot fresh without spamming.
        using var timer = new Timer(_ => Kick(), null, 2000, 2000);

        await exit.Task;
        return 0;
    }

    static void CleanOldCovers()
    {
        try
        {
            foreach (var f in Directory.EnumerateFiles(coverDir))
                if (DateTime.UtcNow - File.GetLastWriteTimeUtc(f) > TimeSpan.FromDays(2)) File.Delete(f);
        }
        catch { }
    }

    // ---------- sessions ----------

    static void Resync()
    {
        lock (gate)
        {
            IReadOnlyList<GlobalSystemMediaTransportControlsSession> now;
            try { now = mgr.GetSessions(); } catch { now = Array.Empty<GlobalSystemMediaTransportControlsSession>(); }

            foreach (var t in list.ToArray())
            {
                if (!now.Any(s => s.Equals(t.Session)))
                {
                    t.Alive = false;
                    list.Remove(t);
                }
            }

            foreach (var s in now)
            {
                if (list.Any(t => t.Session.Equals(s))) continue;
                var t = new Tracked { Session = s, Id = SafeAumid(s) };
                s.MediaPropertiesChanged += (_, _) => { if (t.Alive) _ = RefreshAsync(t); };
                s.PlaybackInfoChanged += (_, _) => { if (t.Alive) Kick(); };
                s.TimelinePropertiesChanged += (_, _) => { if (t.Alive) Kick(); };
                list.Add(t);
                _ = RefreshAsync(t);
            }
        }
        Kick();
    }

    static string SafeAumid(GlobalSystemMediaTransportControlsSession s)
    {
        try { return s.SourceAppUserModelId ?? ""; } catch { return ""; }
    }

    static string FriendlyName(string aumid)
    {
        if (string.IsNullOrEmpty(aumid)) return "";
        string n = aumid;
        int bang = n.IndexOf('!');
        if (bang > 0) n = n[..bang];               // UWP: "Family_hash!App"
        int us = n.IndexOf('_');
        if (us > 0) n = n[..us];
        if (n.EndsWith(".exe", StringComparison.OrdinalIgnoreCase)) n = n[..^4];

        return n.ToLowerInvariant() switch
        {
            "chrome" => "Google Chrome",
            "msedge" => "Microsoft Edge",
            "spotify" => "Spotify",
            "brave" => "Brave",
            "opera" => "Opera",
            "vivaldi" => "Vivaldi",
            "yandex" => "Yandex Browser",
            _ => n,
        };
    }

    // ---------- track info + cover ----------

    static async Task RefreshAsync(Tracked t)
    {
        try
        {
            var p = await t.Session.TryGetMediaPropertiesAsync();
            if (!t.Alive) return;

            string title = p?.Title ?? "", artist = p?.Artist ?? "", album = p?.AlbumTitle ?? "";
            string key = $"{artist}|{title}|{album}";
            bool changed = key != t.TrackKey;

            t.Title = title; t.Artist = artist; t.Album = album;
            t.TrackKey = key;
            Kick();

            if (title.Length > 0 && (changed || (t.Cover.Length == 0 && !t.CoverBusy)))
                _ = LoadCoverAsync(t, ++t.CoverGen, changed);
        }
        catch (Exception e) { Console.Error.WriteLine("RefreshAsync: " + e.Message); }
    }

    // Players often publish the new artwork a moment after the new title, so we retry a few times.
    // On a track change we wait for artwork that differs from the previous one; on the last try we accept anything.
    static async Task LoadCoverAsync(Tracked t, int gen, bool trackChanged)
    {
        t.CoverBusy = true;
        try
        {
            string previous = t.Cover;
            for (int i = 0; i < CoverDelays.Length; i++)
            {
                await Task.Delay(CoverDelays[i]);
                if (!t.Alive || gen != t.CoverGen) return;

                var p = await t.Session.TryGetMediaPropertiesAsync();
                byte[]? bytes = await ReadThumbAsync(p?.Thumbnail);
                bool last = i == CoverDelays.Length - 1;

                if (bytes != null)
                {
                    string name = SaveCover(bytes);
                    if (name != previous || !trackChanged || last)
                    {
                        t.Cover = name;
                        Kick();
                        return;
                    }
                }
                else if (last)
                {
                    t.Cover = "";
                    Kick();
                }
            }
        }
        catch (Exception e) { Console.Error.WriteLine("LoadCoverAsync: " + e.Message); }
        finally { if (gen == t.CoverGen) t.CoverBusy = false; }
    }

    static string SaveCover(byte[] bytes)
    {
        string hash = Convert.ToHexString(SHA1.HashData(bytes))[..16].ToLowerInvariant();
        string ext = bytes.Length > 3 && bytes[0] == 0x89 && bytes[1] == 0x50 ? ".png" : ".jpg";
        string name = hash + ext;
        string path = Path.Combine(coverDir, name);
        if (!File.Exists(path))
        {
            try { File.WriteAllBytes(path, bytes); } catch { }
        }
        return name;
    }

    static async Task<byte[]?> ReadThumbAsync(IRandomAccessStreamReference? thumb)
    {
        if (thumb == null) return null;
        try
        {
            using var stream = await thumb.OpenReadAsync();
            if (stream == null || stream.Size == 0 || stream.Size > 20_000_000) return null;
            var buf = new byte[stream.Size];
            using var reader = new DataReader(stream);
            uint loaded = await reader.LoadAsync((uint)stream.Size);
            if (loaded != stream.Size) return null;
            reader.ReadBytes(buf);
            return IsImage(buf) ? buf : null;
        }
        catch { return null; }
    }

    static bool IsImage(byte[] d) =>
        d.Length >= 4 &&
        ((d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) ||                           // JPEG
         (d[0] == 0x89 && d[1] == 0x50 && d[2] == 0x4E && d[3] == 0x47));           // PNG

    // ---------- output ----------

    static void Kick()
    {
        if (Interlocked.Exchange(ref kickPending, 1) == 1) return;
        _ = Task.Run(async () =>
        {
            await Task.Delay(100);
            Interlocked.Exchange(ref kickPending, 0);
            Publish();
        });
    }

    static void Publish()
    {
        var items = new List<object>();
        long nowMs = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();

        lock (gate)
        {
            foreach (var t in list)
            {
                bool playing = false;
                try { playing = t.Session.GetPlaybackInfo()?.PlaybackStatus == GlobalSystemMediaTransportControlsSessionPlaybackStatus.Playing; } catch { }

                long pos = 0, dur = 0, upd = nowMs;
                try
                {
                    var tl = t.Session.GetTimelineProperties();
                    if (tl != null)
                    {
                        pos = (long)(tl.Position - tl.StartTime).TotalMilliseconds;
                        dur = (long)(tl.EndTime - tl.StartTime).TotalMilliseconds;
                        long u = tl.LastUpdatedTime.ToUnixTimeMilliseconds();
                        if (u > 0) upd = u;
                    }
                }
                catch { }

                items.Add(new
                {
                    id = t.Id,
                    app = FriendlyName(t.Id),
                    title = t.Title,
                    artist = t.Artist,
                    album = t.Album,
                    playing,
                    cover = t.Cover,
                    pos = Math.Max(0, pos),
                    dur = Math.Max(0, dur),
                    upd,
                });
            }
        }

        string json = JsonSerializer.Serialize(new { type = "sessions", sessions = items });
        lock (outLock)
        {
            if (json == lastJson) return;
            lastJson = json;
            try
            {
                var bytes = System.Text.Encoding.UTF8.GetBytes(json + "\n");
                stdout.Write(bytes, 0, bytes.Length);
                stdout.Flush();
            }
            catch { exit.TrySetResult(); } // stdout closed -> OBS is gone
        }
    }
}
