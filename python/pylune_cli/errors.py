"""Custom exception hierarchy for pylune build, codegen, and linking errors."""

from __future__ import annotations


class PyluneError(Exception):
    """Base exception raised for all recoverable pylune CLI and build failures."""


class ConfigError(PyluneError):
    """Raised when `pyproject.toml` or `moon.mod` is missing or malformed."""


class MbtiParseError(PyluneError):
    """Raised when a `pkg.generated.mbti` interface declaration cannot be parsed."""


class CodegenError(PyluneError):
    """Raised when an unsupported MoonBit signature is encountered during codegen."""


class BuildError(PyluneError):
    """Raised when `moon`, the C compiler, or symbol verification fails."""
