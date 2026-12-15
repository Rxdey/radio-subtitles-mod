// 从 SixNG dispatch 导出文件生成离线回放，独立抽取每个变量，不能据此推断游戏实际触发概率。
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";

const [, , input, output] = process.argv;
if (!input || !output) throw new Error("用法：node diagnostics/check-dispatch-grammar.mjs dispatch.json 输出目录");

const { grammars } = JSON.parse(readFileSync(input, "utf8"));
const fixed = new Set();
const samples = new Set();
const variants = new Set();
const slots = new Set();
const events = new Set();
const landmarks = new Set();
const vocabulary = new Set();
const rootKey = name => name.trim().toLowerCase();

function expand(line, rules, sample, depth = 0) {
    if (depth > 8) throw new Error("调度变量递归过深：" + line.template);
    const words = line.parts.map((part, i) => {
        if (part.kind === "literal") return part.text;
        const choices = rules.get(part.slot_name)?.lines;
        if (!choices?.length) throw new Error("未知调度变量：" + part.slot_name);
        const index = sample ? (sample * 17 + i * 7 + depth) % choices.length : 0;
        return expand(choices[index], rules, sample, depth + 1);
    });
    return words.join(" ").replace(/\s+/g, " ").replace(/ +([.,!?;:])/g, "$1").trim();
}

const CHECKS = {
    "air unit name": "Copy @. Calling air now.",
    "suspect age": "Suspect is @, black male.",
    "a vehicle adjective": "Suspect is driving @ sedan.",
    "aircraft class": "We're getting locational data from a presumed stolen @. Standby for further details.",
    "automobile class": "Suspect is driving a blue @.",
    "vehicle era": "Suspect's vehicle is a @ Albany Devanity.",
    "speed mph": "Suspect just hit @.",
    "direction": "Suspect is heading @ doing 90mph.",
    "street": "Possible theft on @.",
    "area": "Dispatching 2-4-2 to @.",
    "a clothing colors": "They're wearing @ jacket.",
    "clothing top type": "She's wearing a blue @.",
    "clothing bottom type": "They're wearing a white shirt and @.",
    "clothing full body type": "He's wearing a striped @.",
    "a headgear": "Suspect reportedly now wearing @.",
    "a automobile model": "Suspect's vehicle is @.",
    "in area": "Getting reports of a theft @.",
    "a crime": "Getting reports of @ in Little Cuba.",
    "police unit name": "I did not copy @.",
    "street crossing": "Units initiating road closure on @.",
    "building name on street": "We have reports of a theft at the @.",
    "specific building with address - enterable only": "Getting reports of a theft at @.",
    "compound location": "Receiving reports of gang activity at @.",
    "suspect height": "She's approximately @ and wearing a jacket.",
};

for (const grammar of grammars) {
    const rules = new Map(grammar.rules.map(rule => [rule.name, rule]));
    const untested = new Set(grammar.slots.map(slot => slot.name));
    const roots = new Set(grammar.root_events.map(rootKey));
    for (const rule of grammar.rules) {
        if (rule.name === "specific building" || rule.name === "specific building - enterable only") {
            for (const line of rule.lines) landmarks.add("Suspect just passed " + line.template + ".");
        }
        const check = CHECKS[rule.name];
        if (check) for (const line of rule.lines) slots.add(check.replace("@", expand(line, rules, 0)));
        if (!roots.delete(rootKey(rule.name))) continue;
        events.add(rule.key_hash);
        for (const line of rule.lines) {
            // 对每种变量选一条确实引用它的根句式，轮换词表里的所有取值。
            for (const [index, part] of line.parts.entries()) {
                if (!part.slot_name || !untested.delete(part.slot_name)) continue;
                for (const value of rules.get(part.slot_name).lines) {
                    const parts = [...line.parts];
                    parts[index] = { kind: "literal", text: expand(value, rules, 0) };
                    vocabulary.add(expand({ parts }, rules, 0));
                }
            }
            const first = expand(line, rules, 0);
            samples.add(first);
            if (line.parts.every(part => part.kind === "literal")) fixed.add(first);
            else for (let i = 1; i <= 6; ++i) variants.add(expand(line, rules, i));
        }
    }
    if (roots.size) throw new Error("未识别的根规则：" + [...roots].join(", "));
}

mkdirSync(output, { recursive: true });
for (const [name, lines] of Object.entries({ fixed, samples, variants, slots, landmarks, vocabulary })) {
    if (!lines.size) throw new Error("空样本：" + name);
    const log = Array.from(lines, text => "[PoliceDispatchPlayback] Started: " + text);
    writeFileSync(join(output, name + ".log"), log.join("\n") + "\n");
    console.log(name, lines.size);
}
console.log("不同根规则哈希", events.size);
