from __future__ import annotations

import math
from typing import Any


TERMINAL_FAILURES = {"FAIL", "ERROR"}
TERMINAL_INCOMPLETE = {"BLOCKED", "NOT_RUN"}


def overall_status(checks: list[dict[str, Any]]) -> str:
    required = [check for check in checks if check.get("severity") == "required"]
    if any(check.get("status") in TERMINAL_FAILURES for check in required):
        return "FAILED"
    if any(check.get("status") in TERMINAL_INCOMPLETE for check in required):
        return "INCOMPLETE"
    return "PASSED"


def evaluate_rule(
    rule: dict[str, Any], metrics_by_case: dict[str, dict[str, Any]], severity: str
) -> dict[str, Any]:
    check = {
        "check_id": rule["id"],
        "tier": rule.get("tier", "Q1"),
        "severity": severity,
        "status": "ERROR",
        "metric": rule["metric"],
        "operator": rule["operator"],
        "measurements": [],
    }
    try:
        case_ids = [rule["case"]] if "case" in rule else list(rule.get("case_group", []))
        if not case_ids:
            raise ValueError("rule has no case or case_group")
        values: list[Any] = []
        for case_id in case_ids:
            case_metrics = metrics_by_case.get(case_id)
            if case_metrics is None:
                raise ValueError(f"no metrics for case {case_id}")
            if rule["metric"] not in case_metrics:
                raise ValueError(f"metric {rule['metric']} missing for case {case_id}")
            value = case_metrics[rule["metric"]]
            values.append(value)
            check["measurements"].append({"case_id": case_id, "value": value})

        operator = rule["operator"]
        threshold = rule.get("threshold")
        passed = _apply_operator(operator, values, threshold, rule)
        check["status"] = "PASS" if passed else "FAIL"
        if threshold is not None:
            check["threshold"] = threshold
        if not passed:
            check["reason"] = _criterion(rule)
    except (KeyError, TypeError, ValueError, ArithmeticError) as exc:
        check["status"] = "ERROR"
        check["reason"] = str(exc)
    return check


def _apply_operator(
    operator: str, values: list[Any], threshold: Any, rule: dict[str, Any]
) -> bool:
    if operator == "finite":
        return all(
            bool(value) if isinstance(value, bool) else isinstance(value, (int, float)) and math.isfinite(value)
            for value in values
        )
    if operator in {"lt", "lte", "gt", "gte"}:
        if threshold is None or len(values) != 1:
            raise ValueError(f"{operator} requires one value and a threshold")
        value = values[0]
        return {
            "lt": value < threshold,
            "lte": value <= threshold,
            "gt": value > threshold,
            "gte": value >= threshold,
        }[operator]
    if operator == "between":
        bounds = rule.get("bounds")
        if not isinstance(bounds, list) or len(bounds) != 2 or len(values) != 1:
            raise ValueError("between requires one value and two bounds")
        return bounds[0] <= values[0] <= bounds[1]
    if operator == "monotonic":
        if len(values) < 2:
            raise ValueError("monotonic requires at least two values")
        if rule.get("direction") == "decreasing":
            return all(left > right for left, right in zip(values, values[1:]))
        return all(left < right for left, right in zip(values, values[1:]))
    if operator == "ordered":
        if len(values) < 2:
            raise ValueError("ordered requires at least two values")
        if rule.get("direction") == "increasing":
            return all(left < right for left, right in zip(values, values[1:]))
        return all(left > right for left, right in zip(values, values[1:]))
    if operator in {"ratio_lt", "ratio_gt"}:
        if len(values) != 2 or threshold is None:
            raise ValueError(f"{operator} requires two values and a threshold")
        if operator == "ratio_lt":
            return values[0] < values[1] * threshold
        return values[0] > values[1] * threshold
    if operator == "approx":
        tolerance = rule.get("tolerance")
        if len(values) != 1 or threshold is None or tolerance is None:
            raise ValueError("approx requires one value, threshold, and tolerance")
        return abs(values[0] - threshold) <= tolerance
    raise ValueError(f"unsupported operator: {operator}")


def _criterion(rule: dict[str, Any]) -> str:
    if "threshold" in rule:
        return f"expected {rule['operator']} {rule['threshold']}"
    if "bounds" in rule:
        return f"expected between {rule['bounds']}"
    return f"expected {rule['operator']} {rule.get('direction', '')}".rstrip()
