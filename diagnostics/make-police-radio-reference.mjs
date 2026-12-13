import { closeSync, openSync, readFileSync, readSync, statSync, writeFileSync } from "node:fs";
import { gunzipSync } from "node:zlib";

const BLOCK_BYTES = 2048;
const MAX_BLOCKS = 8;
const MAX_PACKET_BYTES = 1275;
const MIN_PACKET_BYTES = 32;
// 分块内完整收集：跳过片头进入播放时也有相邻包可交叉确认。
const PACKETS_PER_BLOCK = Math.floor(BLOCK_BYTES / (MIN_PACKET_BYTES + 2));
const MIN_SIGNATURES = 2;
const FNV_OFFSET = 14695981039346656037n;
const FNV_PRIME = 1099511628211n;

function hashPacket(packet) {
    let hash = FNV_OFFSET;
    for (const value of packet) {
        hash = BigInt.asUintN(64, (hash ^ BigInt(value)) * FNV_PRIME);
    }
    return hash;
}

function collectSignatures(archive, offset, bytes) {
    const data = Buffer.alloc(Math.min(bytes, BLOCK_BYTES * MAX_BLOCKS));
    if (readSync(archive, data, 0, data.length, offset) !== data.length) {
        throw new Error(`Could not read stream data at 0x${offset.toString(16)}.`);
    }

    const signatures = new Set();
    // 逐块读取小端包长度，让每个指纹只覆盖编码后的 Opus 包。
    for (let block = 0; block < data.length; block += BLOCK_BYTES) {
        const end = Math.min(block + BLOCK_BYTES, data.length);
        let packets = 0;
        for (let header = block; header + 2 <= end && packets < PACKETS_PER_BLOCK;) {
            const length = data.readUInt16LE(header);
            const start = header + 2;
            if (!length || length > MAX_PACKET_BYTES || start + length > end) {
                break;
            }
            header = start + length;
            if (length >= MIN_PACKET_BYTES) {
                signatures.add(hashPacket(data.subarray(start, header)));
                ++packets;
            }
        }
    }
    return signatures;
}

function main() {
    const [indexPath, archivePath, outputPath] = process.argv.slice(2);
    if (!indexPath || !archivePath || !outputPath) {
        throw new Error("Usage: node make-police-radio-reference.mjs <audio index> <audio.rpf> <header output>");
    }

    const index = JSON.parse(gunzipSync(readFileSync(indexPath)).toString("utf8"));
    if (index.version !== 3 || index.archive !== "audio.rpf" || !Array.isArray(index.banks) ||
        statSync(archivePath).size !== index.archive_size) {
        throw new Error("The audio index does not match the expected archive and format.");
    }

    const names = new Map();
    for (const bank of index.banks) {
        for (const [id, name] of Object.entries(bank.names ?? {})) {
            if (/^(?:air_unit_(?:gen|one|two)_)?dispatch_[a-z0-9_]+$/.test(name)) {
                names.set(Number(id), name);
            }
        }
    }

    const clips = [];
    const signatures = new Map();
    const archive = openSync(archivePath, "r");
    try {
        for (const bank of index.banks) {
            for (const [stream, samples, rate, codec, , layout, offset, bytes] of bank.streams) {
                // 值为 1 的布局是 2 KiB 分块语音。音乐分轨使用不同布局。
                if (!names.has(stream) || codec !== 11 || layout !== 1 || offset < 0 ||
                    !bytes || offset + bytes > bank.size) {
                    continue;
                }

                const hashes = collectSignatures(archive, bank.off + offset, bytes);
                if (hashes.size < MIN_SIGNATURES) {
                    continue;
                }
                const clipIndex = clips.length;
                clips.push({ bank: bank.off, stream, samples, rate, name: names.get(stream) });
                for (const hash of hashes) {
                    // 同一个包出现在不同录音时，舍弃该指纹，避免误报版本。
                    signatures.set(hash, signatures.has(hash) ? -1 : clipIndex);
                }
            }
        }
    } finally {
        closeSync(archive);
    }

    const hitsPerClip = new Uint32Array(clips.length);
    for (const clipIndex of signatures.values()) {
        if (clipIndex >= 0) {
            ++hitsPerClip[clipIndex];
        }
    }
    const selected = new Uint32Array(clips.length);
    const rows = [];
    for (const [clipIndex, clip] of clips.entries()) {
        if (hitsPerClip[clipIndex] >= MIN_SIGNATURES) {
            selected[clipIndex] = rows.length;
            rows.push(`    {0x${clip.bank.toString(16)}ull, 0x${clip.stream.toString(16)}u, ${clip.samples}u, ${clip.rate}u, "${clip.name}"},`);
        }
    }

    const matches = [...signatures].filter(([, clipIndex]) =>
        clipIndex >= 0 && hitsPerClip[clipIndex] >= MIN_SIGNATURES);
    matches.sort(([left], [right]) => left < right ? -1 : left > right ? 1 : 0);
    if (!matches.length) {
        throw new Error("No distinct police radio signatures were recovered.");
    }
    const fingerprints = matches.map(([hash, clipIndex]) =>
        `    {0x${hash.toString(16)}ull, ${selected[clipIndex]}u},`);
    writeFileSync(outputPath, [
        "// Generated from the local audio archive. Includes fingerprints only.",
        "constexpr Clip CLIPS[] = {", ...rows, "};",
        "constexpr Fingerprint FINGERPRINTS[] = {", ...fingerprints, "};", "",
    ].join("\n"), "utf8");
    console.log(`Built ${fingerprints.length} distinct packet fingerprints for ${rows.length} recordings.`);
}

try {
    main();
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}
