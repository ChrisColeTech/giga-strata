"""Measure streamed NemoChonk chat, long code review and structured tool calling."""
import argparse
import json
import time
from pathlib import Path

import requests

parser = argparse.ArgumentParser()
parser.add_argument("--port", type=int, default=1234)
parser.add_argument("--case", choices=["chat", "code", "tool", "all"], default="all")
args = parser.parse_args()
base = f"http://127.0.0.1:{args.port}/v1"
session = requests.Session()
session.trust_env = False
models = session.get(base + "/models", timeout=10)
models.raise_for_status()
model = models.json()["data"][0]["id"]
if "nemochonk" not in model.lower():
    raise SystemExit(f"Unexpected model: {model}")


def run(case, prompt, **extra):
    if args.case not in ("all", case):
        return
    body = dict(model=model, stream=True, cache_prompt=False, reasoning_effort="low",
                temperature=0, seed=42, max_tokens=1536,
                messages=[{"role": "user", "content": prompt}], **extra)
    start = time.perf_counter()
    text = name = arguments = ""
    first = visible = finish = None
    timings = {}
    with session.post(base + "/chat/completions", json=body, stream=True, timeout=600) as response:
        response.raise_for_status()
        for line in response.iter_lines(chunk_size=1):
            if not line.startswith(b"data: ") or line == b"data: [DONE]":
                continue
            data = json.loads(line[6:])
            if "error" in data:
                raise RuntimeError(data["error"])
            timings = data.get("timings", timings)
            for choice in data.get("choices", []):
                delta = choice["delta"]
                content = delta.get("content") or ""
                calls = delta.get("tool_calls") or []
                elapsed = round(time.perf_counter() - start, 3)
                if content or calls:
                    visible = visible or elapsed
                if content or calls or delta.get("reasoning_content") or delta.get("reasoning"):
                    first = first or elapsed
                text += content
                for call in calls:
                    function = call.get("function", {})
                    name += function.get("name") or ""
                    arguments += function.get("arguments") or ""
                finish = choice.get("finish_reason") or finish
    print(json.dumps(dict(model=model, case=case, first_s=first, visible_s=visible,
                          wall_s=round(time.perf_counter() - start, 3), timings=timings,
                          finish=finish, answer=text, tool=name, arguments=arguments)), flush=True)
    if case == "chat":
        assert text.strip().rstrip(".").lower() == "paris", text
    elif case == "code":
        assert finish == "stop" and "K7M4" in text and ">= " in text
        assert timings["prompt_n"] >= 5000
    else:
        assert name == "get_weather" and json.loads(arguments)["city"] == "Paris"


run("chat", "What is the capital of France? Reply with the city name only.")
root = Path(__file__).resolve().parents[1] / "src" / "core"
sources = "\n".join((root / path).read_text(encoding="utf-8") for path in
                    ("gguf/layout_reader.cpp", "launch/command_builder.cpp",
                     "launch/run_planner.cpp", "plan/buffer_model.cpp"))
run("code", """Review this C++ change. Ticket K7M4. Proposed function:
bool validLayer(int layer, int count) {
    if (layer < 0 || layer > count) return false;
    return true;
}
Related project source for context:
""" + sources + """
Review ONLY the proposed validLayer function at the start. Indices are zero-based.
Give the ticket ID, the corrected C++ function, an explanation and three boundary tests.
Use spaces around comparison operators.""")
run("tool", "Call get_weather for Paris.", tools=[{
    "type": "function", "function": {"name": "get_weather", "description": "Look up weather.",
    "parameters": {"type": "object", "properties": {"city": {"type": "string"}}, "required": ["city"]}}}])
