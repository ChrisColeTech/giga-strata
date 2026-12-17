"""Send a fresh million-token retrieval request to the local NemoChonk server."""
import json
import random
import time

import requests

s = requests.Session()
s.trust_env = False
url = "http://127.0.0.1:1234/"
model = s.get(url + "v1/models", timeout=10).json()["data"][0]["id"]
slot = s.get(url + "slots", timeout=10).json()[0]
if "nemochonk" not in model.lower() or slot["n_ctx"] < 1048576 or slot["is_processing"]:
    raise SystemExit("Need an idle NemoChonk server with a 1M slot")

rng = random.Random(1278)
rows = ["record %05d: %08X" % (i, rng.getrandbits(32)) for i in range(98000)]
targets = [13, 42000, 84000]
keys = ["AZURE-4581", "FOREST-2387", "OCEAN-6972"]
for i, key in zip(targets, keys):
    rows[i] = f"record {i:05d}: {key}"

text = "Find records in this log.\n" + "\n".join(rows)
response = s.post(url + "tokenize", json=dict(content=text, add_special=False), timeout=120)
response.raise_for_status()
tokens = response.json()["tokens"]
assert len(tokens) > 1000000
response = s.post(url + "detokenize", json=dict(tokens=tokens[:1000000]), timeout=120)
response.raise_for_status()
prompt = response.json()["content"]
assert all(key in prompt for key in keys)
prompt += "\nGive the exact values of records 00013, 42000 and 84000, in that order. Reply with just the values."
start = time.monotonic()
with s.post(url + "v1/chat/completions", json=dict(
        model=model, messages=[dict(role="user", content=prompt)], stream=True,
        cache_prompt=False, reasoning_effort="low", max_tokens=1024, temperature=0),
        stream=True, timeout=14400) as result:
    result.raise_for_status()
    text = ""
    visible = None
    timings = {}
    for line in result.iter_lines(chunk_size=1):
        if not line.startswith(b"data: ") or line == b"data: [DONE]":
            continue
        event = json.loads(line[6:])
        if "error" in event:
            raise RuntimeError(event["error"])
        timings = event.get("timings", timings)
        for choice in event.get("choices", []):
            text += choice["delta"].get("content") or ""
            if text and visible is None:
                visible = time.monotonic() - start
print(json.dumps(dict(timings=timings, visible_s=visible, total_s=time.monotonic() - start,
                      answer=text, matches=[key in text for key in keys])))
assert timings["prompt_n"] >= 1000000 and all(key in text for key in keys)
