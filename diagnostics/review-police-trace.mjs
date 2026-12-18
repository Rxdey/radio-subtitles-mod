// node diagnostics/review-police-trace.mjs ViceHook.log [dispatch.json] [report.json]
// 事件序号只在各自通道内有效。不同通道只列候选，禁止按最近时间确定角色。
import { createReadStream, readFileSync, writeFileSync } from "node:fs";
import { createInterface } from "node:readline";
import assert from "node:assert/strict";

function readRules(path) {
    const rules = new Map();
    if (!path) return rules;
    const { grammars } = JSON.parse(readFileSync(path, "utf8"));
    for (const grammar of grammars) {
        for (const rule of grammar.rules) {
            if (rule.is_lookup_table) continue;
            const key = parseInt(rule.key_hash, 16);
            if (!rules.has(key)) rules.set(key, []);
            rules.get(key).push({ grammar: grammar.entry_id, name: rule.name });
        }
    }
    return rules;
}

const voiceKey = row => [row.session, row.task, row.line, row.bound].join("/");

function compareIncident(info, player) {
    if (info?.linked !== "1" || !(Number(info.incident) >= 0) || !player) return "unknown";
    if (info.incident === player.active) return "active";
    if (info.incident === player.inclusive) return "inclusive";
    if (!(Number(player.active) >= -1 && Number(player.inclusive) >= -1)) return "unknown";
    return player.active === "-1" && player.inclusive === "-1" ? "noPlayerCase" : "different";
}

function reviewRoutes(playback, routes, players, readFailures) {
    const byTask = new Map(routes.map(row => [voiceKey(row), row]));
    const cases = {};
    let transitions = 0, paired = 0;
    for (const play of playback) {
        play.caseInfo = byTask.get(voiceKey(play));
        // 只取开始前一轮内的玩家快照，避免菜单暂停或会话切换造成错配。
        play.player = players.findLast(p => p.session === play.session &&
            p.tick <= play.tick && play.tick - p.tick <= 1500);
        play.relation = compareIncident(play.caseInfo, play.player);
        cases[play.relation] = (cases[play.relation] ?? 0) + 1;
        const stage = play.voice?.find(v => v.phase === "transition5");
        if (!stage) continue;
        ++transitions;
        play.stage5FromStartMs = stage.tick - play.tick;
        if (play.subtitleTick !== undefined) {
            ++paired;
            play.subtitleMinusStage5Ms = play.subtitleTick - stage.tick;
        }
    }
    return { reports: routes.length, snapshots: players.length, readFailures, cases, transitions, paired };
}

async function review(lines, rules) {
    const playback = [], audio = [], built = [], tasks = [], retired = [];
    const results = new Map();
    const samples = [], voices = [], players = [], routes = [];
    let readFailures = 0;
    let voiceDrops = 0;
    let session = 0;
    const pendingText = [];
    for await (const line of lines) {
        const record = line.match(/\[Police(DispatchPlayback|RadioProbe|Subtitle|Line|Task|Unstarted|Audio|Voice|Player|Route)\] (.*)/);
        if (!record) continue;
        const [, channel, body] = record;
        if (body.startsWith("Voice task observers:")) {
            ++session;
            pendingText.length = 0;
        }
        if (channel === "DispatchPlayback" && body.startsWith("Started: ")) {
            pendingText.push(body.slice(9));
            continue;
        }
        const fields = Object.fromEntries(Array.from(body.matchAll(/(\w+)=(\S+)/g), m => [m[1], m[2]]));
        if (channel === "Audio" && fields.queued) {
            const queued = Number(fields.queued), decoded = Number(fields.decoded), mixed = Number(fields.slotMatch);
            samples.push({ ...fields, session, decodeMs: decoded ? decoded - queued : null,
                slotMs: mixed ? mixed - queued : null });
            continue;
        }
        if (!fields.tick) continue;
        const row = { ...fields, session, tick: Number(fields.tick) };
        if (channel === "Player") players.push(row);
        if (channel === "Route") {
            if (row.readFailures) readFailures += Number(row.readFailures);
            else if (row.task) routes.push(row);
        }
        if (channel === "Voice") {
            if (row.phase) voices.push(row);
            if (row.drops) voiceDrops += Number(row.drops);
        }
        if (channel === "Unstarted") retired.push(row);
        if (channel === "Line") built.push(row);
        if (channel === "Task") tasks.push(row);
        if (channel === "DispatchPlayback" && body.startsWith("seq=")) {
            // 旧版正文和序号为相邻两行。发生交错时整批留空，避免把台词分给错误事件。
            if (pendingText.length === 1) row.text = pendingText[0];
            if (pendingText.length > 1) pendingText.fill(null);
            pendingText.pop();
            if (row.selection === "observed") row.rules = rules.get(Number(row.rule)) ?? [];
            playback.push(row);
        }
        if (channel === "RadioProbe" && body.startsWith("decoder match:")) {
            row.clip = body.split(" ")[2];
            audio.push(row);
        }
        if (channel === "Subtitle" && row.seq) {
            const key = [session, row.source, row.seq, row.start].join("/");
            if (!results.has(key)) results.set(key, []);
            results.get(key).push(row);
        }
    }
    for (const [source, rows] of [["dispatch", playback], ["officer", audio]]) {
        for (const row of rows) {
            const events = results.get([row.session, source, row.seq, row.tick].join("/")) ?? [];
            row.results = events.map(e => e.result);
            row.subtitleTick = events.find(e => ["caption-active", "ambient-dim", "ambient-active"].includes(e.result))?.tick;
        }
    }
    const lineKey = row => [row.session, row.line, row.textHash].join("/");
    const taskKey = row => [lineKey(row), row.task, row.bound ?? row.tick].join("/");
    const bound = new Set(tasks.filter(row => row.result === "bound").map(lineKey));
    const started = new Set(playback.map(taskKey));
    const pending = tasks.filter(row => row.result === "bound" && !started.has(taskKey(row)));
    const byLine = new Map(built.map(row => [lineKey(row), row]));
    const outcomes = new Map(retired.map(row => [[row.session, row.line, row.bound].join("/"), row]));
    const unstarted = pending.map(task => {
        const line = byLine.get(lineKey(task));
        const outcome = outcomes.get([task.session, task.line, task.tick].join("/"));
        return { task, line, rules: line?.known === "1" ? rules.get(Number(line.rule)) ?? [] : [],
            reason: outcome?.result ?? "unobserved", updates: outcome?.updates, lastState: outcome?.lastState };
    });
    for (const clip of audio) {
        // 调度回应是独立播报。保留下一条的时间差，绝不据此合并或覆盖字幕。
        const next = playback.find(play => play.session === clip.session && play.tick >= clip.tick);
        if (next && next.tick - clip.tick <= 4000) {
            clip.nextDispatch = { seq: next.seq, delayMs: next.tick - clip.tick, rules: next.rules };
        }
        clip.candidates = [];
        for (const play of playback) {
            const deltaMs = clip.tick - play.tick;
            if (play.session !== clip.session || Math.abs(deltaMs) > 2000) continue;
            const sharedTokens = ["task", "controller", "command"].filter(key =>
                clip.packetContext && !/^0+$/.test(clip.packetContext) && clip.packetContext === play[key]);
            clip.candidates.push({ dispatchSeq: play.seq, deltaMs, sharedTokens });
        }
    }
    const summary = {
        formatted: built.length, withoutBinding: built.filter(row => !bound.has(lineKey(row))).length,
        bindingFailed: tasks.filter(row => row.result !== "bound").length,
        boundWithoutStart: pending.length,
        expired: unstarted.filter(row => row.reason === "expired").length,
        reused: unstarted.filter(row => row.reason === "reused").length,
        playback: playback.length, withText: playback.filter(row => row.text).length, ruleResolved: playback.filter(row => row.rules?.length).length,
        ambiguous: playback.filter(row => row.selection === "ambiguous").length,
        audio: audio.length, audioWithResult: audio.filter(row => row.results.length).length,
        nearby: audio.filter(row => row.candidates.length).length,
        tokenOverlap: audio.filter(row => row.candidates.some(c => c.sharedTokens.length)).length
    };
    if (voices.length || voiceDrops) {
        // 地址可能复用，使用本次绑定的时间和行号隔离。结束请求单独保留。
        const byTask = new Map(playback.map(row => [voiceKey(row), row]));
        for (const voice of voices) {
            const play = byTask.get(voiceKey(voice));
            if (!play) continue;
            (play.voice ??= []).push({ ...voice, fromStartMs: voice.tick - play.tick });
        }
        summary.instances = {
            events: voices.length, drops: voiceDrops,
            linked: playback.filter(row => row.voice).length,
            confirmedEnds: playback.filter(row => row.voice?.some(v => v.phase === "finished")).length,
            unconfirmed: voices.filter(v => v.phase === "unconfirmed").length,
            timedOut: voices.filter(v => v.phase === "timeout").length
        };
    }
    // 调度窗口只是候选。即使混音槽匹配也不说明该任务最终可听。
    if (samples.length) {
        for (const source of ["officer", "candidate"]) {
            const group = samples.filter(sample => sample.source === source);
            const signatures = group.filter(sample => sample.signature === "1");
            summary[source + "Samples"] = {
                queued: group.length, dequeued: group.filter(sample => sample.decodeMs !== null).length,
                signatures: signatures.length, unobserved: signatures.filter(sample => sample.scans === "0").length,
                slotMatches: signatures.filter(sample => sample.slotMs !== null).length
            };
        }
    }
    if (routes.length || players.length || readFailures || voices.some(v => v.phase === "transition5"))
        summary.routing = reviewRoutes(playback, routes, players, readFailures);
    return { summary, built, tasks, playback, audio, unstarted, samples, voices, routes, players };
}

async function check() {
    const sample = [
        "[PoliceLine] tick=90 line=2 textHash=x",
        "[PoliceTask] tick=99 line=2 textHash=x task=A result=bound",
        "[PoliceDispatchPlayback] Started: Test message",
        "[PoliceDispatchPlayback] seq=1 tick=100 line=2 textHash=x bound=99 task=A selection=observed rule=0x11",
        "[PoliceDispatchPlayback] seq=2 tick=200 task=B selection=ambiguous rule=0x11",
        "[PoliceRadioProbe] decoder match: sample seq=1 tick=110 packetContext=A",
        "[PoliceSubtitle] source=officer seq=1 start=110 tick=120 result=outside-pursuit",
        "[PoliceSubtitle] source=dispatch seq=1 start=100 tick=150 result=caption-active",
        "[PoliceRadioProbe] decoder match: sample seq=2 tick=3000 packetContext=A",
        "[PoliceTask] tick=3010 line=3 textHash=y task=A result=bound",
        "[PoliceUnstarted] tick=3160 line=3 bound=3010 result=reused updates=3 lastState=2",
        "[PoliceTask] tick=4000 line=4 textHash=z task=B result=bound",
        "[PoliceUnstarted] tick=24000 line=4 bound=4000 result=expired updates=0 lastState=0",
        "[PoliceDispatchPlayback] Voice task observers: ready / ready.",
        "[PoliceRadioProbe] decoder match: sample seq=1 tick=110 packetContext=A"
    ];
    const report = await review(sample, new Map([[17, ["sample"]]]));
    assert.deepEqual(report.summary, { formatted: 1, withoutBinding: 0, bindingFailed: 0, boundWithoutStart: 2, expired: 1, reused: 1,
        playback: 2, withText: 1, ruleResolved: 1, ambiguous: 1, audio: 3, audioWithResult: 1, nearby: 1, tokenOverlap: 1 });
    assert.deepEqual(report.audio[0].candidates.map(c => c.sharedTokens), [["task"], []]);
    assert.deepEqual(report.playback[0].results, ["caption-active"]);
    assert.equal(report.audio[0].nextDispatch.delayMs, 90);
    assert.equal(report.unstarted[0].lastState, "2");
    const voice = await review([
        "[PoliceVoice] tick=88 line=2 bound=80 task=A phase=update state=2",
        "[PoliceDispatchPlayback] seq=1 tick=100 line=2 bound=80 task=A",
        "[PoliceVoice] tick=112 line=2 bound=80 task=A phase=ending reason=4",
        "[PoliceVoice] tick=113 line=2 bound=80 task=A phase=finished state=6 result=4",
        "[PoliceVoice] tick=125 line=2 bound=120 task=A phase=update state=2",
        "[PoliceVoice] tick=130 drops=1"
    ], new Map());
    assert.deepEqual(voice.playback[0].voice.map(v => v.fromStartMs), [-12, 12, 13]);
    assert.equal(voice.summary.instances.confirmedEnds, 1);
    assert.equal(voice.summary.instances.drops, 1);
    const routed = await review([
        "[PolicePlayer] tick=70 active=-1 inclusive=7 stars=0",
        "[PoliceRoute] tick=80 line=2 bound=80 task=A linked=1 incident=7",
        "[PoliceDispatchPlayback] seq=1 tick=100 line=2 bound=80 task=A",
        "[PolicePlayer] tick=105 active=7 inclusive=7 stars=1",
        "[PoliceSubtitle] source=dispatch seq=1 start=100 tick=110 result=ambient-dim",
        "[PoliceVoice] tick=180 line=2 bound=80 task=A phase=transition5 state=5",
        "[PoliceRoute] tick=1900 line=2 bound=1900 task=A linked=1 incident=7",
        "[PoliceDispatchPlayback] seq=2 tick=2000 line=2 bound=1900 task=A",
        "[PoliceVoice] tick=2100 line=2 bound=1900 task=A phase=ending state=5",
        "[PoliceRoute] tick=2200 readFailures=2"
    ], new Map());
    assert.deepEqual(routed.summary.routing, { reports: 2, snapshots: 2, readFailures: 2,
        cases: { inclusive: 1, unknown: 1 }, transitions: 1, paired: 1 });
    assert.equal(routed.playback[0].subtitleMinusStage5Ms, -70);
    for (const id of ["-1", "-2"])
        assert.equal(compareIncident({ linked: "1", incident: id }, { active: id }), "unknown");
    const test = await review([
        "[PoliceAudio] source=officer officer=1 queued=101 decoded=120 slotMatch=167 signature=1 scans=6",
        "[PoliceAudio] source=candidate nearbyLine=2 queued=111 decoded=122 slotMatch=0 signature=1 scans=0",
        "[PoliceAudio] source=candidate nearbyLine=2 queued=112 decoded=0 slotMatch=0 signature=0 scans=0"
    ], new Map());
    assert.equal(test.samples[0].slotMs, 66);
    assert.equal(test.samples[2].decodeMs, null);
    assert.equal(test.summary.officerSamples.slotMatches, 1);
    assert.equal(test.summary.candidateSamples.unobserved, 1);
}

const [log, grammar, output] = process.argv.slice(2);
await check();
if (log) {
    const lines = createInterface({ input: createReadStream(log, "utf8"), crlfDelay: Infinity });
    const report = await review(lines, readRules(grammar));
    if (output) writeFileSync(output, JSON.stringify(report, null, 2), { flag: "wx" });
    console.log(report.summary);
}
