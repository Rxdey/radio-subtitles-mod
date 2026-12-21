import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { createReadStream, writeFileSync, renameSync } from 'node:fs';
import { createInterface } from 'node:readline';

const [reference, archive, output] = process.argv.slice(2);
const HEADER = 'audio_id\tduration_ms\tzh_hans\tsource_text';
const CREDIT = '# LocalizationPlus community translators, selected and reindexed under CC BY-SA 4.0\n' +
    '# https://github.com/liusihang/GTAVI-LocalizationPlus-Translations\n' +
    '# https://creativecommons.org/licenses/by-sa/4.0/ (third-party rights excluded)\n';

// 同一 stream 在不同语音库中可能有不同警号，必须保留 bank。
async function readClips() {
    const clips = new Map();
    const lines = createInterface({ input: createReadStream(reference), crlfDelay: Infinity });
    for await (const line of lines) {
        if (line.startsWith('};') && clips.size) return clips;
        if (!line.trimStart().startsWith('{')) continue;
        const match = line.match(/\{0x([a-f0-9]+)ull, 0x([a-f0-9]+)u, (\d+)u, (\d+)u, "([^"]+)"/);
        if (!match) throw Error('Unexpected police clip row: ' + line);
        const [, bank, stream, samples, rate, name] = match;
        const id = 'audio_' + bank + '_' + stream.padStart(8, '0');
        if (clips.has(id) || !Number(rate)) throw Error('Invalid recording: ' + id);
        clips.set(id, { name, ms: Math.round(samples * 1000 / rate), count: 0 });
    }
    throw Error('Incomplete police clip table');
}

async function matchWorksheet(clips) {
    // 只流式读取 TSV，不把解压后的百万行工作表写入磁盘。
    const child = spawn('tar.exe', ['-xOf', archive, 'clips/'], { stdio: ['ignore', 'pipe', 'inherit'] });
    const exited = once(child, 'close');
    let sheets = 0;
    const lines = createInterface({ input: child.stdout, crlfDelay: Infinity });
    lines.on('line', line => {
        if (line.includes('reference_zh_hans\ttranslation\ttrack\taudio_id\ttiming\t')) {
            ++sheets;
            return;
        }
        const id = line.match(/\baudio_[a-f0-9]+_[a-f0-9]{8}\b/)?.[0];
        const clip = clips.get(id);
        if (!clip) return;
        ++clip.count;
        const [original, text, , track, audio, timing, speaker] = line.split('\t');
        // 调度标注与警员事件名冲突时，不能把调度原文当作警员回复。
        if (speaker === 'Central/heli dispatch') {
            clip.conflict = true;
            return;
        }
        const time = timing?.match(/^00:00:00,000 --> 00:(\d\d):(\d\d),(\d{3})$/);
        if (track !== id || audio !== id || !time || !text?.trim() || text.includes('\uFFFD')) return;
        const end = time[1] * 60000 + time[2] * 1000 + Number(time[3]);
        // 工作表和游戏采样数的毫秒取整方式略有差异。
        if (Math.abs(end - clip.ms) <= 1) {
            clip.text = text.trim();
            clip.original = original.trim();
        }
    });
    const [code] = await exited;
    if (code !== 0 || !sheets) throw Error('Cannot read police worksheet, tar exit ' + code);
}

const clips = await readClips();
await matchWorksheet(clips);
const rows = [];
for (const [id, clip] of clips) {
    if (clip.count !== 1 || !clip.text) {
        console.warn('Summary fallback:', id, clip.name, clip.count === 0 ? 'missing' :
            clip.count > 1 ? 'ambiguous' : clip.conflict ? 'speaker conflict' : 'invalid text or timing');
        continue;
    }
    rows.push([id, clip.ms, clip.text, clip.original].join('\t'));
}
if (!rows.length) throw Error('No matching police replies');
writeFileSync(output + '.tmp', CREDIT + HEADER + '\n' + rows.join('\n') + '\n');
renameSync(output + '.tmp', output);
console.log('Police replies:', rows.length, '/', clips.size, 'validated by bank, stream and duration.');
