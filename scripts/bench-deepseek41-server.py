"""Replay the same greedy single-slot completion, with prompt reuse disabled."""
import argparse
import json
import time
import requests
from urllib3.util.retry import Retry

parser = argparse.ArgumentParser()
parser.add_argument("--port", type=int, default=1234)
parser.add_argument("--runs", type=int, default=2)
parser.add_argument("--tokens", type=int, default=64)
args = parser.parse_args()
base = f"http://127.0.0.1:{args.port}"
session = requests.Session()
session.trust_env = False
session.mount("http://", requests.adapters.HTTPAdapter(max_retries=Retry(
    total=45, connect=3, status_forcelist=[503], allowed_methods={"GET"},
    backoff_factor=1, backoff_max=10)))
response = session.get(base + "/v1/models", timeout=15)
response.raise_for_status()
model = response.json()["data"][0]["id"]
body = {
    "prompt": "The following is a numbered list of the first 100 positive integers and their squares:\n1. 1 squared is 1\n2. 2 squared is 4\n3.",
    "temperature": 0, "seed": 42, "n_predict": args.tokens,
    "cache_prompt": False, "stream": False
}
for run in range(args.runs):
    start = time.perf_counter()
    response = session.post(base + "/completion", json=body, timeout=1800)
    response.raise_for_status()
    result = response.json()
    print(json.dumps(dict(model=model, run=run+1, wall_s=round(time.perf_counter()-start, 3),
                          timings=result["timings"], content=result["content"])), flush=True)
