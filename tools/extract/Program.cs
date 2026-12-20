// SPDX-License-Identifier: GPL-3.0-or-later
// Copies Non-Stop-Pop FM's raw audio streams, the track name text and the radio icon atlas
// out of a GTA V Enhanced install. extract_station.py turns the result into a station library.
using CodeWalker.GameFiles;
using CodeWalker.Utils;

if (args.Length != 2)
{
    Console.Error.WriteLine("usage: Extract <GTA V Enhanced folder> <output folder>");
    return 2;
}
var gameDir = args[0];
var outDir = args[1];

GTA5Keys.GenerateV2(File.ReadAllBytes(Path.Combine(gameDir, "GTA5_Enhanced.exe")), null);
if (GTA5Keys.PC_AES_KEY == null)
{
    Console.Error.WriteLine("No archive key found in GTA5_Enhanced.exe");
    return 1;
}
GTA5Keys.LoadFromPath("", true, Convert.ToBase64String(GTA5Keys.PC_AES_KEY));
RpfManager.IsGen9 = true;

Directory.CreateDirectory(outDir);
ExportStreams(Archive.Open(gameDir, "x64/audio/sfx/RADIO_02_POP.rpf"), Path.Combine(outDir, "streams"));
ExportTrackNames(Archive.Open(gameDir, "update/update2.rpf"), Path.Combine(outDir, "trackid.tsv"));
ExportIconAtlas(Archive.Open(gameDir, "update/update.rpf"), Path.Combine(outDir, "radio_icons.dds"));
return 0;

// Writes one MP3 per stream and a streams.tsv index of container, stream name and sample count.
static void ExportStreams(RpfFile archive, string outDir)
{
    Directory.CreateDirectory(outDir);
    using var index = new StreamWriter(Path.Combine(outDir, "streams.tsv"));
    var entries = Archive.Files(archive).Where(file => file.Name.EndsWith(".awc")).ToList();
    var containers = entries.Select(entry => Path.GetFileNameWithoutExtension(entry.Name)).ToList();
    foreach (var entry in entries)
    {
        var awc = new AwcFile();
        awc.Load(entry.File.ExtractFile(entry), entry);
        if (!string.IsNullOrEmpty(awc.ErrorMessage)) throw new InvalidDataException($"{entry.Path}: {awc.ErrorMessage}");
        var container = Path.GetFileNameWithoutExtension(entry.Name);
        var names = SpeechNames.For(container, containers);
        foreach (var stream in awc.Streams)
        {
            string name;
            byte[] data;
            if (awc.MultiChannelFlag)
            {
                // The multichannel source holds the interleaved blocks; its channels are the real streams.
                if (stream.StreamSource == null) continue;
                name = stream.Name;
                data = MultiChannelMp3.Channel(awc, stream.StreamSource, stream.StreamChannelIndex);
            }
            else
            {
                name = names.TryGetValue(stream.StreamInfo.Id, out var known) ? known : $"0x{stream.StreamInfo.Id:X8}";
                data = stream.DataChunk.Data;
            }
            var file = $"{container}/{name}.mp3";
            Directory.CreateDirectory(Path.Combine(outDir, container));
            File.WriteAllBytes(Path.Combine(outDir, file), data);
            index.WriteLine($"{container}\t{name}\t{stream.SampleCount}\t{file}");
        }
    }
}

static void ExportTrackNames(RpfFile archive, string path)
{
    var entry = Archive.Files(archive).Single(file => file.Path.EndsWith(@"american_rel.rpf\trackid.gxt2"));
    var text = new Gxt2File();
    text.Load(entry.File.ExtractFile(entry), entry);
    using var output = new StreamWriter(path);
    foreach (var line in text.TextEntries) output.WriteLine($"{line.Hash:X8}\t{line.Text}");
}

static void ExportIconAtlas(RpfFile archive, string path)
{
    var entry = Archive.Files(archive).Single(file => file.Path.EndsWith(@"scaleform_generic.rpf\hud.ytd"));
    var dictionary = new YtdFile();
    dictionary.Load(entry.File.ExtractFile(entry), entry);
    var atlas = dictionary.TextureDict.Textures.data_items.Single(texture => texture.Name == "gtav_radio_stations_texture_512");
    File.WriteAllBytes(path, DDSIO.GetDDSFile(atlas));
}

static class Archive
{
    public static RpfFile Open(string gameDir, string relativePath)
    {
        var archive = new RpfFile(Path.Combine(gameDir, relativePath), relativePath);
        var errors = new List<string>();
        archive.ScanStructure(null, errors.Add);
        if (errors.Count > 0) throw new InvalidDataException($"{relativePath}: {string.Join("; ", errors)}");
        return archive;
    }

    public static IEnumerable<RpfFileEntry> Files(RpfFile archive)
    {
        foreach (var entry in archive.AllEntries.OfType<RpfFileEntry>()) yield return entry;
        foreach (var child in archive.Children ?? [])
            foreach (var entry in Files(child)) yield return entry;
    }
}

// Speech streams are stored under a hash of their name. These are the patterns the station uses.
static class SpeechNames
{
    public static Dictionary<uint, string> For(string container, IEnumerable<string> containers)
    {
        IEnumerable<string> prefixes = container switch
        {
            "general" => ["general"],
            "time" => ["morning", "evening"],
            "to" => ["to_ad", "to_news"],
            // Intros are named after the song they lead into, and each song has its own container.
            "intro" => containers,
            _ => [],
        };
        var names = new Dictionary<uint, string>();
        foreach (var prefix in prefixes)
            for (var number = 1; number < 100; number++)
            {
                var name = $"{prefix}_{number:D2}";
                names[JenkHash.GenHash(name) & 0x1FFFFFFF] = name;
            }
        return names;
    }
}

// The block layout and the repeated-frame rule follow vgmstream's awc_streamfile.h (ISC licence).
// Each block starts with a 24-byte entry per channel and a 4-byte seek entry per frame, padded
// to 2 KB. Then come each channel's MP3 frames back to back, each run padded to 16 bytes. When
// a channel's skip field is set, its run opens with skip / 1152 frames repeated from the end of
// the previous block, which must be dropped.
static class MultiChannelMp3
{
    const int SamplesPerFrame = 1152;

    public static byte[] Channel(AwcFile awc, AwcStream source, int channelIndex)
    {
        var data = source.DataChunk.Data;
        var blockSize = (int)source.StreamFormatChunk.BlockSize;
        var channelCount = (int)source.StreamFormatChunk.ChannelCount;
        using var output = new MemoryStream();
        for (var blockStart = 0; blockStart < data.Length; blockStart += blockSize)
        {
            var block = new byte[Math.Min(blockSize, data.Length - blockStart)];
            Buffer.BlockCopy(data, blockStart, block, 0, block.Length);
            if (awc.MultiChannelEncryptFlag && !awc.WholeFileEncrypted) AwcFile.Decrypt_RSXXTEA(block);

            var frameEntries = 0;
            for (var channel = 0; channel < channelCount; channel++)
            {
                frameEntries += BitConverter.ToInt32(block, channel * 24 + 4);
            }
            var headerSize = channelCount * 24 + frameEntries * 4;
            var runStart = (headerSize + 0x7FF) / 0x800 * 0x800;
            for (var channel = 0; channel < channelIndex; channel++)
            {
                runStart += (BitConverter.ToInt32(block, channel * 24 + 20) + 15) / 16 * 16;
            }
            var skipSamples = BitConverter.ToInt32(block, channelIndex * 24 + 8);
            var runLength = BitConverter.ToInt32(block, channelIndex * 24 + 20);

            var position = runStart;
            for (var repeated = 0; repeated < skipSamples / SamplesPerFrame; repeated++)
            {
                var length = FrameLength(block, position);
                if (length == 0) throw new InvalidDataException("Repeated MPEG frame has no valid header");
                position += length;
            }
            output.Write(block, position, runStart + runLength - position);
        }
        return output.ToArray();
    }

    static readonly int[] Mpeg1Kbps = [0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320];
    static readonly int[] Mpeg2Kbps = [0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160];

    // Length of the MPEG layer III frame at position, or 0 when no valid header is there.
    static int FrameLength(byte[] data, int position)
    {
        if (position + 4 > data.Length || data[position] != 0xFF || (data[position + 1] & 0xE6) != 0xE2) return 0;
        var mpeg1 = (data[position + 1] & 0x08) != 0;
        var bitrateIndex = data[position + 2] >> 4;
        var rateIndex = (data[position + 2] >> 2) & 3;
        if (bitrateIndex == 0 || bitrateIndex == 15 || rateIndex == 3) return 0;
        int[] rates = mpeg1 ? [44100, 48000, 32000] : [22050, 24000, 16000];
        var bitrate = (mpeg1 ? Mpeg1Kbps : Mpeg2Kbps)[bitrateIndex] * 1000;
        var padding = (data[position + 2] >> 1) & 1;
        return (mpeg1 ? 144 : 72) * bitrate / rates[rateIndex] + padding;
    }
}
