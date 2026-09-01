from __future__ import annotations

from pathlib import Path
from typing import Any
import xml.etree.ElementTree as ET

from .protocol import write_json


def markdown_report(report: dict[str, Any]) -> str:
    project = report["project"]
    lines = [
        f"# AQG Report — {project['id']}",
        "",
        f"- Overall: **{report['overall_status']}**",
        f"- Suite: `{report['suite']}`",
        f"- Revision: `{project.get('revision', 'unknown')}`",
        f"- Dirty: `{str(project.get('dirty', False)).lower()}`",
        f"- Tool: `aqg {report['tool']['version']}`",
        "",
        "| Tier | Check | Severity | Status | Measurements |",
        "|---|---|---|---|---|",
    ]
    for check in report.get("checks", []):
        measurements = "; ".join(
            f"{item['case_id']}={_format_value(item['value'])}"
            for item in check.get("measurements", [])
        )
        if not measurements:
            measurements = check.get("reason", "")
        lines.append(
            f"| {check.get('tier', '')} | `{check['check_id']}` | "
            f"{check['severity']} | **{check['status']}** | {measurements} |"
        )
    lines.extend(
        [
            "",
            "## Evidence Boundary",
            "",
            "This report covers only the checks listed above. Plugin validators, host loading, UI,",
            "and listening are not implied unless their own Q4-Q6 checks appear as PASS.",
            "",
        ]
    )
    return "\n".join(lines)


def junit_report(report: dict[str, Any]) -> str:
    checks = report.get("checks", [])
    failures = sum(check["status"] == "FAIL" for check in checks)
    errors = sum(check["status"] == "ERROR" for check in checks)
    skipped = sum(check["status"] in {"BLOCKED", "NOT_RUN", "WAIVED"} for check in checks)
    suite = ET.Element(
        "testsuite",
        name=f"aqg.{report['suite']}",
        tests=str(len(checks)),
        failures=str(failures),
        errors=str(errors),
        skipped=str(skipped),
    )
    for check in checks:
        case = ET.SubElement(
            suite,
            "testcase",
            classname=f"aqg.{check.get('tier', 'Q1')}",
            name=check["check_id"],
        )
        message = check.get("reason", check["status"])
        if check["status"] == "FAIL":
            ET.SubElement(case, "failure", message=message)
        elif check["status"] == "ERROR":
            ET.SubElement(case, "error", message=message)
        elif check["status"] in {"BLOCKED", "NOT_RUN", "WAIVED"}:
            ET.SubElement(case, "skipped", message=message)
    return ET.tostring(suite, encoding="unicode", xml_declaration=True) + "\n"


def write_reports(report_dir: str | Path, report: dict[str, Any]) -> None:
    target = Path(report_dir)
    target.mkdir(parents=True, exist_ok=True)
    write_json(target / "report.json", report)
    (target / "report.md").write_text(markdown_report(report), encoding="utf-8")
    (target / "junit.xml").write_text(junit_report(report), encoding="utf-8")


def _format_value(value: Any) -> str:
    if isinstance(value, bool):
        return str(value).lower()
    if isinstance(value, float):
        return f"{value:.8g}"
    return str(value)
