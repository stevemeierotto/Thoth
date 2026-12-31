#!/usr/bin/env python3
"""M0.2: resolved Compose configs must publish Engine ports on IPv4 loopback only.

Uses `docker compose config` and does not start containers.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class TestFailure(Exception):
    pass


def compose_config(files: list[str], extra_env: dict[str, str] | None = None) -> dict:
    env = os.environ.copy()
    env.pop("COMPOSE_FILE", None)
    env.pop("COMPOSE_PROJECT_NAME", None)
    env.pop("THOTH_ENGINE_PUBLISH_PORT", None)
    env.pop("THOTH_ENVIRONMENT_LABEL", None)
    if extra_env:
        env.update(extra_env)
    cmd = ["docker", "compose"]
    for path in files:
        cmd.extend(["-f", path])
    cmd.extend(["config", "--format", "json"])
    proc = subprocess.run(
        cmd,
        cwd=ROOT,
        env=env,
        check=False,
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        raise TestFailure(
            f"{' '.join(cmd)} failed ({proc.returncode}): {proc.stderr.strip()}"
        )
    try:
        return json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        raise TestFailure(f"compose config JSON parse failed: {exc}") from exc


def published_ports(service: dict) -> list[dict]:
    ports = service.get("ports") or []
    if not isinstance(ports, list):
        raise TestFailure(f"ports is not a list: {ports!r}")
    return ports


def require_loopback_publish(stack: str, service_name: str, ports: list[dict], published: str) -> None:
    if not ports:
        raise TestFailure(f"{stack}: {service_name} has no published ports")
    for port in ports:
        host_ip = str(port.get("host_ip") or "")
        published_port = str(port.get("published") or "")
        target = port.get("target")
        if host_ip != "127.0.0.1":
            raise TestFailure(
                f"{stack}: {service_name} publish host_ip={host_ip!r} published={published_port!r}; "
                "expected 127.0.0.1"
            )
        if published_port != published:
            raise TestFailure(
                f"{stack}: {service_name} published={published_port!r}; expected {published}"
            )
        if service_name == "thoth-engine" and int(target) != 8090:
            raise TestFailure(f"{stack}: thoth-engine target={target!r}; expected 8090")


def require_engine_bind(stack: str, engine: dict) -> None:
    env = engine.get("environment") or {}
    bind = str(env.get("THOTH_ENGINE_BIND") or "")
    if bind != "0.0.0.0":
        raise TestFailure(f"{stack}: THOTH_ENGINE_BIND={bind!r}; expected 0.0.0.0")


def check_stack(stack: str, files: list[str], engine_port: str, extra_env: dict[str, str] | None = None) -> None:
    config = compose_config(files, extra_env)
    services = config.get("services") or {}
    engine = services.get("thoth-engine")
    if not engine:
        raise TestFailure(f"{stack}: thoth-engine service missing")
    require_engine_bind(stack, engine)
    require_loopback_publish(stack, "thoth-engine", published_ports(engine), engine_port)

    for inference_name, default_port in (("llama-server", "8080"), ("llama-embed-server", "8081")):
        service = services.get(inference_name)
        if not service:
            continue
        ports = published_ports(service)
        if not ports:
            continue
        require_loopback_publish(stack, inference_name, ports, default_port)


def main() -> int:
    stacks = [
        ("DEV", ["docker-compose.yml"], "8090", None),
        (
            "C6",
            ["docker-compose.yml", "docker/compose.isolated.yml", "docker/compose.c6.yml"],
            "8091",
            {
                "COMPOSE_PROJECT_NAME": "thoth-c6",
                "THOTH_ENGINE_PUBLISH_PORT": "8091",
                "THOTH_ENVIRONMENT_LABEL": "C6-LIVE",
            },
        ),
        (
            "EGAR",
            ["docker-compose.yml", "docker/compose.isolated.yml"],
            "8092",
            {
                "COMPOSE_PROJECT_NAME": "thoth-egar",
                "THOTH_ENGINE_PUBLISH_PORT": "8092",
                "THOTH_ENVIRONMENT_LABEL": "EGAR-LAB",
            },
        ),
        (
            "TOKEN-CHAR",
            ["docker-compose.yml", "docker/compose.isolated.yml", "docker/compose.token-char.yml"],
            "8093",
            {
                "COMPOSE_PROJECT_NAME": "thoth-char",
                "THOTH_ENGINE_PUBLISH_PORT": "8093",
                "THOTH_ENVIRONMENT_LABEL": "TOKEN-CHAR",
            },
        ),
        ("CI", ["docker-compose.yml", "docker/compose.ci.yml"], "8090", None),
        ("P100", ["docker-compose.yml", "docker/compose.p100-host-chat.yml"], "8090", None),
        (
            "DEV-port-override",
            ["docker-compose.yml"],
            "18090",
            {"THOTH_ENGINE_PUBLISH_PORT": "18090"},
        ),
    ]
    try:
        for stack, files, port, extra_env in stacks:
            check_stack(stack, files, port, extra_env)
            print(f"PASS {stack}: engine 127.0.0.1:{port}->8090 bind=0.0.0.0")
    except TestFailure as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    print("PASS: Compose Engine publishes are loopback-only")
    return 0


if __name__ == "__main__":
    sys.exit(main())
