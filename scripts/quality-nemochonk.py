"""Paired local quality evaluation. Requires requests and mini-racer (isolated V8)."""
import argparse
import ast
import json
import random
import re
import time
from pathlib import Path

import requests
from py_mini_racer import MiniRacer

parser = argparse.ArgumentParser()
parser.add_argument("label")
parser.add_argument("--port", type=int, default=1234)
parser.add_argument("--regrade", action="store_true")
parser.add_argument("--count", type=int, help="cases per js, crux and math group (default 30, 20, 20)")
parser.add_argument("--groups", nargs="+", default=["js", "crux", "math", "tools", "32k", "128k"])
args = parser.parse_args()
folder = Path(__file__).resolve().parents[1] / "logs" / "nemo-eval"
folder.mkdir(parents=True, exist_ok=True)
base = f"http://127.0.0.1:{args.port}/"
s = requests.Session()
s.trust_env = False
model = s.get(base + "v1/models", timeout=10).json()["data"][0]["id"]
assert "nemochonk" in model.lower()
out = folder / (args.label + ".jsonl")
seed = 20261217


def dataset(group):
    dest = folder / (group + ".json")
    if not dest.exists():
        if group == "js":
            url = ("https://datasets-server.huggingface.co/rows?dataset=nuprl%2FMultiPL-E"
                   "&config=humaneval-js&split=test&length=100&offset=")
            rows = [r["row"] for n in (0, 100) for r in requests.get(url + str(n), timeout=60).json()["rows"]]
        else:
            path = {"math": "openai/grade-school-math/master/grade_school_math/data/test.jsonl",
                    "crux": "facebookresearch/cruxeval/main/data/cruxeval.jsonl"}[group]
            r = requests.get("https://raw.githubusercontent.com/" + path, timeout=60)
            r.raise_for_status()
            rows = [json.loads(line) for line in r.text.splitlines()]
        dest.write_text(json.dumps(rows))
    return json.loads(dest.read_text())


def cases(group):
    if group in ("js", "crux", "math"):
        rows = dataset(group)
        for i in random.Random(seed).sample(range(len(rows)), min(len(rows), args.count or (30 if group == "js" else 20))):
            row = rows[i]
            if group == "js":
                yield row["name"], ("Implement this JavaScript function. Return the complete function only, "
                                    "without tests or explanations.\n" + row["prompt"]), row["tests"]
            elif group == "math":
                yield str(i), row["question"] + "\nReturn just the final number.", row["answer"].split("#### ")[-1]
            else:
                yield row["id"], ("What does this Python 3 function return? Reply only with the exact Python literal "
                                  "including quotes for strings.\n" + row["code"] + "\nf(" + row["input"] + ")"), row["output"]
    elif group in ("tools", "qualified"):
        for i in range(5):
            repo = ["lint", "core", "ui", "docs", "cli"][i]
            if group == "qualified":
                repo = "example-org/" + repo
            n = 170 + i
            yield f"read{i}", f"Show issue #{n} in {repo}, without its comments.", ("read_issue", dict(repo=repo, number=n, comments=False))
            yield f"list{i}", f"In {repo}, list the latest {i+2} closed issues, not PRs.", ("list_issues", dict(repo=repo, state="closed", limit=i+2))
            yield f"edit{i}", f"On {repo} issue #{n} replace the labels with just bug and urgent in this order. Leave state unchanged.", ("set_labels", dict(repo=repo, number=n, labels=["bug","urgent"]))
            yield f"pr{i}", f"Get PR {n} from {repo} with comments. Ignore issue {n+1}.", ("read_pr", dict(repo=repo, number=n, comments=True))
    else:
        count = int(group[:-1]) * 1000
        rng = random.Random(seed + count)
        rows = [f"{i:06d}: {rng.getrandbits(32):08X}" for i in range(count // 7)]
        ids = [13, count // 22, count // 12]
        keys = [rows[i].split()[-1] for i in ids]
        r = s.post(base + "tokenize", json={"content": "\n".join(rows), "add_special": False}, timeout=120)
        tokens = r.json()["tokens"]
        assert len(tokens) >= count
        text = s.post(base + "detokenize", json={"tokens": tokens[:count]}, timeout=120).json()["content"]
        assert all(rows[i] in text for i in ids)
        yield group, text + "\nList only the values for these record IDs in order: " + ", ".join(f"{i:06d}" for i in ids), keys


def tool(name, **props):
    fields = {k: {"type": v} if v != "array" else {"type": v, "items": {"type": "string"}} for k, v in props.items()}
    return dict(type="function", function=dict(name=name, description=name.replace("_", " "),
                parameters=dict(type="object", properties=fields, required=list(fields), additionalProperties=False)))


tools = [tool("read_pr", repo="string", number="integer", comments="boolean"),
         tool("set_labels", repo="string", number="integer", labels="array"),
         tool("list_issues", repo="string", state="string", limit="integer"),
         tool("read_issue", repo="string", number="integer", comments="boolean")]
assertion = """const assert = {deepEqual(a,b) {
    if (a === b) return;
    if (!a || !b || typeof a !== 'object' || typeof b !== 'object' ||
        Array.isArray(a) !== Array.isArray(b) || Object.keys(a).length !== Object.keys(b).length)
        throw Error('wrong answer');
    for (const k of Object.keys(b)) {
        if (!Object.hasOwn(a,k)) throw Error('missing key');
        this.deepEqual(a[k], b[k]);
    }
}};"""


def grade(group, text, calls, expected):
    match = re.search(r"```(?:javascript|js|python|py)?\s*\n([\s\S]*?)```", text)
    answer = (match[1] if match else text).strip()
    if group == "js":
        # The MultiPL-E JS remove_vowels fixture has literal line breaks inside JS strings.
        expected = expected.replace("abcdef\nghijklm", "abcdef\\nghijklm").replace("bcdf\nghjklm", "bcdf\\nghjklm")
        with MiniRacer() as vm:
            vm.eval(answer, timeout_sec=2, max_memory=64 << 20)
            vm.eval(expected.replace("const assert = require('node:assert');", assertion),
                    timeout_sec=3, max_memory=64 << 20)
        return True
    if group == "crux":
        return ast.literal_eval(answer) == ast.literal_eval(expected)
    if group == "math":
        return float(answer.replace(",", "").removesuffix("%")) == float(expected.replace(",", ""))
    if group in ("tools", "qualified"):
        if len(calls) != 1:
            return False
        call = calls[0]["function"]
        return call["name"] == expected[0] and json.loads(call["arguments"]) == expected[1]
    return re.findall(r"\b[0-9A-F]{8}\b", answer) == expected


results = [json.loads(line) for line in out.read_text(encoding="utf8").splitlines()] if out.exists() else []
assert all(r["model"] == model for r in results)
for group in args.groups:
    for key, prompt, expected in cases(group):
        prior = next((r for r in results if r["group"] == group and r["id"] == key), None)
        if args.regrade and prior:
            try:
                prior["ok"] = grade(group, prior["answer"], prior["calls"], expected)
                prior["error"] = ""
            except Exception as exc:
                prior["ok"], prior["error"] = False, str(exc)[:180]
        if prior:
            continue
        payload = dict(model=model, messages=[dict(role="user", content=prompt)], temperature=0, seed=42,
                       cache_prompt=False, reasoning_effort="low", max_tokens=2048 if group == "js" else 1536)
        if group in ("tools", "qualified"):
            payload["tools"] = tools
        start = time.monotonic()
        response = s.post(base + "v1/chat/completions", json=payload, timeout=14400)
        response.raise_for_status()
        elapsed = time.monotonic() - start
        result = response.json()
        choice = result["choices"][0]
        message = choice["message"]
        answer = message.get("content") or ""
        calls = message.get("tool_calls") or []
        error = ""
        try:
            ok = grade(group, answer, calls, expected)
        except Exception as exc:
            ok, error = False, str(exc)[:180]
        record = dict(model=model, group=group, id=key, ok=ok, seconds=round(elapsed, 3),
                      finish=choice["finish_reason"], answer=answer, calls=calls,
                      timings=result["timings"], error=error)
        with out.open("a", encoding="utf8") as f:
            print(json.dumps(record), file=f)
        results.append(record)
    part = [r for r in results if r["group"] == group]
    print(group, sum(r["ok"] for r in part), "/", len(part), round(sum(r["seconds"] for r in part), 1),
          "s, failed:", [r["id"] for r in part if not r["ok"]], flush=True)
if args.regrade:
    out.write_text("".join(json.dumps(r) + "\n" for r in results), encoding="utf8")
