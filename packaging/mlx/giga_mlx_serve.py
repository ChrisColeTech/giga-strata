"""Giga Strata's launcher for mlx-vlm's OpenAI-compatible server (docs/08 sections 2 and 4).

    python3 -I -B -u giga_mlx_serve.py --model <folder> --host 127.0.0.1 --port N [mlx_vlm.server options]
    python3 -I -B giga_mlx_serve.py --list-models

Serving runs mlx_vlm.server's own command line unchanged, with two differences that make it
answer like llama-server:
- every text request's "model" field is rewritten to the loaded folder. mlx-vlm treats that
  field as a load target, so a client configured with any other name ("default", "gpt-4o")
  would unload the model and try to fetch that name from Hugging Face. llama-server ignores it.
- GET /models and /v1/models describe the loaded model in llama-server's shape (id, owned_by,
  architecture, meta with context, vocabulary, embedding, parameters and size, plus the
  Ollama-style "models" list), read from its config.json and safetensors headers. mlx-vlm's own
  answer is the bare folder path and whatever else is in the Hugging Face cache.

--list-models prints, as JSON, the architectures this mlx-vlm can run and its model-type
remapping table, so the app can grey out folders it cannot serve without importing MLX.
"""

import argparse
import json
import logging
import math
import pkgutil
import struct
import sys
import time
from pathlib import Path

# The text-generation endpoints whose JSON body carries a "model". Image, audio, embedding and
# rerank endpoints load other kinds of model and keep the client's value.
PINNED_PATHS = frozenset(
    prefix + path
    for prefix in ("", "/v1")
    for path in (
        "/chat/completions",
        "/responses",
        "/responses/input_tokens",
        "/responses/compact",
        "/messages",
        "/messages/count_tokens",
    )
)


class ModelPinMiddleware:
    """ASGI middleware: sets "model" in the JSON body of PINNED_PATHS POSTs to `model`."""

    def __init__(self, app, model):
        self.app = app
        self.model = model

    async def __call__(self, scope, receive, send):
        if scope["type"] != "http" or scope["method"] != "POST" or scope["path"] not in PINNED_PATHS:
            await self.app(scope, receive, send)
            return
        body = b""
        while True:
            message = await receive()
            if message["type"] != "http.request":
                # The client went away before the body arrived; let the app see that.
                await self.app(scope, _replay([message], receive), send)
                return
            body += message.get("body", b"")
            if not message.get("more_body", False):
                break
        body = self.pinned(body)
        headers = [(name, value) for name, value in scope["headers"] if name.lower() != b"content-length"]
        headers.append((b"content-length", str(len(body)).encode("ascii")))
        scope = dict(scope, headers=headers)
        replayed = _replay([{"type": "http.request", "body": body, "more_body": False}], receive)
        await self.app(scope, replayed, send)

    def pinned(self, body):
        try:
            request = json.loads(body)
        except ValueError:
            return body  # the endpoint reports the malformed body itself
        if not isinstance(request, dict):
            return body
        request["model"] = self.model
        return json.dumps(request).encode("utf-8")


MODELS_PATHS = frozenset(("/models", "/v1/models"))


class ModelsMiddleware:
    """ASGI middleware: answers GET MODELS_PATHS with `body` (built once, at start-up)."""

    def __init__(self, app, body):
        self.app = app
        self.body = body

    async def __call__(self, scope, receive, send):
        if scope["type"] != "http" or scope["method"] != "GET" or scope["path"] not in MODELS_PATHS:
            await self.app(scope, receive, send)
            return
        await send({"type": "http.response.start", "status": 200,
                    "headers": [(b"content-type", b"application/json"),
                                (b"content-length", str(len(self.body)).encode("ascii"))]})
        await send({"type": "http.response.body", "body": self.body})


def _safetensors_headers(folder):
    """Every tensor's (name, dtype, shape) from the folder's safetensors headers (no weights read)."""
    for path in sorted(folder.glob("*.safetensors")):
        with path.open("rb") as file:
            (length,) = struct.unpack("<Q", file.read(8))
            header = json.loads(file.read(length))
        for name, tensor in header.items():
            if name != "__metadata__":
                yield name, tensor["dtype"], tensor["shape"]


def _parameter_count(folder, quantization):
    """Parameters before quantization: a quantized weight packs 32 / bits values per uint32."""
    tensors = list(_safetensors_headers(folder))
    names = {name for name, _, _ in tensors}
    default_bits = quantization.get("bits", 0) if isinstance(quantization, dict) else 0
    count = 0
    for name, dtype, shape in tensors:
        if name.endswith((".scales", ".biases")) and name.rsplit(".", 1)[0] + ".weight" in names:
            continue  # quantization data, not parameters
        values = math.prod(shape)
        module = name.rsplit(".", 1)[0]
        if dtype == "U32" and module + ".scales" in names and default_bits:
            override = quantization.get(module)
            bits = override.get("bits", default_bits) if isinstance(override, dict) else default_bits
            values = values * 32 // bits
        count += values
    return count


def models_body(folder, n_ctx):
    """The /v1/models answer for the MLX model in `folder`, shaped like llama-server's."""
    folder = Path(folder)
    config = json.loads((folder / "config.json").read_text())
    text = config.get("text_config") or config
    has_image = "vision_config" in config
    has_video = has_image and (folder / "video_preprocessor_config.json").exists()
    n_ctx_train = text.get("max_position_embeddings") or config.get("max_position_embeddings") or 0
    try:
        n_params = _parameter_count(folder, config.get("quantization") or {})
    except (OSError, ValueError, KeyError, struct.error):
        n_params = 0
    model_id = folder.name
    inputs = ["text"] + (["image"] if has_image else []) + (["video"] if has_video else [])
    capabilities = ["completion", "multimodal"] if has_image else ["completion"]
    data = {
        "id": model_id,
        "aliases": [],
        "tags": [],
        "object": "model",
        "architecture": {"input_modalities": inputs, "output_modalities": ["text"]},
        "created": int(time.time()),
        "owned_by": "mlx",
        "meta": {
            "n_vocab": text.get("vocab_size") or config.get("vocab_size") or 0,
            "n_ctx": n_ctx or n_ctx_train,
            "n_ctx_train": n_ctx_train,
            "n_embd": text.get("hidden_size") or config.get("hidden_size") or 0,
            "n_params": n_params,
            "size": sum(path.stat().st_size for path in folder.glob("*.safetensors")),
        },
    }
    listing = {
        "name": model_id, "model": model_id, "modified_at": "", "size": "", "digest": "",
        "type": "model", "description": "", "tags": [""], "capabilities": capabilities,
        "parameters": "",
        "details": {"parent_model": "", "format": "mlx", "family": text.get("model_type", ""),
                    "families": [""], "parameter_size": "", "quantization_level": ""},
    }
    return json.dumps({"models": [listing], "object": "list", "data": [data]}).encode("utf-8")


class HealthPollFilter(logging.Filter):
    """The app polls /health every 500 ms while the model loads; keep those out of its log."""

    def filter(self, record):
        return not (isinstance(record.args, tuple) and len(record.args) >= 3 and record.args[2] == "/health")


def _replay(messages, receive):
    pending = list(messages)

    async def replayed():
        # After the body, later receive() calls must reach the client (disconnect detection).
        return pending.pop(0) if pending else await receive()

    return replayed


def list_models():
    from mlx_vlm import models
    from mlx_vlm.speculative import drafters
    from mlx_vlm.utils import MODEL_REMAPPING
    from mlx_vlm.version import __version__

    # Every architecture is a package (models/qwen2/...); the plain modules are shared helpers.
    model_types = sorted(
        module.name
        for package in (models, drafters)
        for module in pkgutil.iter_modules(package.__path__)
        if module.ispkg
    )
    json.dump({"mlx_vlm": __version__, "model_types": model_types, "remapping": MODEL_REMAPPING},
              sys.stdout, indent=1, sort_keys=True)
    sys.stdout.write("\n")


def serve():
    model = argparse.ArgumentParser(add_help=False)
    model.add_argument("--model")
    model.add_argument("--max-kv-size", type=int, default=0)
    known = model.parse_known_args()[0]
    loaded = known.model
    models = models_body(loaded, known.max_kv_size) if loaded else None
    import uvicorn

    from mlx_vlm.server import cli

    run = uvicorn.run

    def pinned_run(target, **options):
        # cli.main passes "mlx_vlm.server:app"; reload is never used, so the object can be wrapped.
        from mlx_vlm.server import app

        run(ModelsMiddleware(ModelPinMiddleware(app, loaded), models) if loaded else app, **options)

    uvicorn.run = pinned_run
    logging.getLogger("uvicorn.access").addFilter(HealthPollFilter())
    sys.argv[0] = "mlx_vlm.server"
    cli.main()


if __name__ == "__main__":
    if sys.argv[1:] == ["--list-models"]:
        list_models()
    else:
        serve()
