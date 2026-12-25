"""Structured logging: one JSON object per line.

Rule for every caller: log identifiers and outcomes, never secrets. Keys,
proofs, tags, signatures and full payer addresses are not passed to a logger
anywhere in this package. As a second line of defence the formatter replaces
the value of any field whose name looks like one of those.
"""

from __future__ import annotations

import json
import logging
import sys
import time
from typing import Any, TextIO

_SENSITIVE_WORDS = frozenset(
    {"key", "secret", "proof", "tag", "signature", "token", "password", "payer", "authorization"}
)
_FIELDS_ATTR = "soundbox_fields"
REDACTED = "[redacted]"


def event(logger: logging.Logger, level: int, name: str, **fields: Any) -> None:
    """Log one named event with its fields."""
    logger.log(level, name, extra={_FIELDS_ATTR: fields})


def info(logger: logging.Logger, name: str, **fields: Any) -> None:
    event(logger, logging.INFO, name, **fields)


def warning(logger: logging.Logger, name: str, **fields: Any) -> None:
    event(logger, logging.WARNING, name, **fields)


def error(logger: logging.Logger, name: str, **fields: Any) -> None:
    event(logger, logging.ERROR, name, **fields)


def _is_sensitive(field_name: str) -> bool:
    words = field_name.lower().replace("-", "_").split("_")
    return not _SENSITIVE_WORDS.isdisjoint(words)


def scrub(fields: dict[str, Any]) -> dict[str, Any]:
    return {k: (REDACTED if _is_sensitive(k) else v) for k, v in fields.items()}


class JsonFormatter(logging.Formatter):
    def format(self, record: logging.LogRecord) -> str:
        entry: dict[str, Any] = {
            "ts": time.strftime("%Y-%m-%dT%H:%M:%S", time.gmtime(record.created))
            + f".{int(record.msecs):03d}Z",
            "level": record.levelname.lower(),
            "logger": record.name,
            "event": record.getMessage(),
        }
        entry.update(scrub(getattr(record, _FIELDS_ATTR, {})))
        if record.exc_info:
            entry["exception"] = self.formatException(record.exc_info)
        return json.dumps(entry, ensure_ascii=False, default=str)


# These libraries log at DEBUG what goes over the wire: frame bytes (tags,
# proofs) and HTTP headers (signatures). They stay at INFO or above whatever
# level the rest of the process logs at.
_WIRE_LOGGERS = ("uvicorn", "uvicorn.error", "websockets", "httpcore")


def quiet_wire_loggers() -> None:
    for name in _WIRE_LOGGERS:
        logging.getLogger(name).setLevel(logging.INFO)
    # httpx logs every request URL at INFO; a gateway's URL may carry an account ID.
    logging.getLogger("httpx").setLevel(logging.WARNING)


def configure(level: str = "INFO", stream: TextIO | None = None) -> None:
    """Send every log record to stderr (or `stream`) as JSON lines."""
    handler = logging.StreamHandler(stream or sys.stderr)
    handler.setFormatter(JsonFormatter())
    root = logging.getLogger()
    root.handlers[:] = [handler]
    root.setLevel(level)
    quiet_wire_loggers()
