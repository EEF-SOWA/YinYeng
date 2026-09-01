class AQGError(Exception):
    """Base error for a controlled AQG failure."""


class ConfigError(AQGError):
    """Project configuration is invalid or unsafe."""


class ProtocolError(AQGError):
    """Adapter input/output violates the selected protocol."""


class AnalysisError(AQGError):
    """An audio artifact cannot be analyzed reliably."""
