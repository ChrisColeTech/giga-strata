"""Giga Strata's launcher for mlx-vlm's OpenAI-compatible server (docs/08 sections 2 and 4).

    python3 -I -B -u giga_mlx_serve.py --model <folder> --host 127.0.0.1 --port N [mlx_vlm.server options]
    python3 -I -B giga_mlx_serve.py --list-models

Serving runs mlx_vlm.server's own command line unchanged, with one difference: every text
request's "model" field is rewritten to the loaded folder. mlx-vlm treats that field as a load
target, so a client configured with any other name ("default", "gpt-4o") would unload the model
and try to fetch that name from Hugging Face. llama-server ignores the field; this makes MLX
behave the same.

--list-models prints, as JSON, the architectures this mlx-vlm can run and its model-type
remapping table, so the app can grey out folders it cannot serve without importing MLX.
"""

import argparse
import json
import logging
import pkgutil
import sys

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
    loaded = model.parse_known_args()[0].model
    import uvicorn

    from mlx_vlm.server import cli

    run = uvicorn.run

    def pinned_run(target, **options):
        # cli.main passes "mlx_vlm.server:app"; reload is never used, so the object can be wrapped.
        from mlx_vlm.server import app

        run(ModelPinMiddleware(app, loaded) if loaded else app, **options)

    uvicorn.run = pinned_run
    logging.getLogger("uvicorn.access").addFilter(HealthPollFilter())
    sys.argv[0] = "mlx_vlm.server"
    cli.main()


if __name__ == "__main__":
    if sys.argv[1:] == ["--list-models"]:
        list_models()
    else:
        serve()
