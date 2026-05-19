from __future__ import annotations

import re
import shutil
import subprocess
import os
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable, Optional


@dataclass
class Expectation:
    kind: str  # "contains" | "not_contains" | "throws" | "no_throw"
    text: str


@dataclass
class TestCase:
    name: str
    direction: str  # "py_to_cpp" | "cpp_to_py" | "app"
    input_language: str
    output_language: str
    input_code: str
    expectations: list[Expectation]


def _decode_cpp_string_literal(s: str) -> str:
    # Handles only escapes used in tests.
    return (
        s.replace(r"\\", "\\")
        .replace(r"\n", "\n")
        .replace(r"\t", "\t")
        .replace(r"\"", "\"")
    )


def _extract_assigned_string(block: str, var: str) -> Optional[str]:
    # Raw string: const std::string py = R"( ... )";
    m = re.search(rf'const\s+std::string\s+{re.escape(var)}\s*=\s*R"\((.*?)\)";', block, re.S)
    if m:
        return m.group(1)

    # Regular string: const std::string py = "....";
    m = re.search(rf'const\s+std::string\s+{re.escape(var)}\s*=\s*"(.*?)";', block, re.S)
    if m:
        return _decode_cpp_string_literal(m.group(1))
    return None


def _extract_string_arg(line: str) -> Optional[str]:
    # Extracts the first "...", handling escaped quotes and backslashes (good enough for our needles).
    m = re.search(r'"((?:\\.|[^"\\])*)"', line)
    if not m:
        return None
    return _decode_cpp_string_literal(m.group(1))


def _split_main_blocks(source: str) -> list[str]:
    main_pos = source.find("int main()")
    if main_pos < 0:
        raise RuntimeError("Не найден int main() в translator_tests.cpp")

    i = source.find("{", main_pos)
    if i < 0:
        raise RuntimeError("Не найдено тело main()")

    blocks: list[str] = []
    depth = 0
    in_dq = False
    in_sq = False
    escaped = False
    raw_delim: Optional[str] = None
    raw_close: Optional[str] = None

    block_start: Optional[int] = None

    while i < len(source):
        c = source[i]

        if raw_close is not None:
            if source.startswith(raw_close, i):
                i += len(raw_close)
                raw_delim = None
                raw_close = None
                continue
            i += 1
            continue

        if in_dq or in_sq:
            if escaped:
                escaped = False
                i += 1
                continue
            if c == "\\":
                escaped = True
                i += 1
                continue
            if in_dq and c == '"':
                in_dq = False
            elif in_sq and c == "'":
                in_sq = False
            i += 1
            continue

        if c == "R" and i + 1 < len(source) and source[i + 1] == '"':
            # R"delim( ... )delim"
            delim_start = i + 2
            paren = source.find("(", delim_start)
            if paren != -1:
                raw_delim = source[delim_start:paren]
                raw_close = ")" + raw_delim + '"'
                i = paren + 1
                continue

        if c == '"':
            in_dq = True
            i += 1
            continue
        if c == "'":
            in_sq = True
            i += 1
            continue

        if c == "{":
            depth += 1
            # main depth==1, тестовый блок depth==2
            if depth == 2:
                block_start = i
            i += 1
            continue

        if c == "}":
            if depth == 2 and block_start is not None:
                blocks.append(source[block_start : i + 1])
                block_start = None
            depth -= 1
            if depth <= 0:
                break
            i += 1
            continue

        i += 1

    return blocks


def parse_test_cases(path: Path) -> list[TestCase]:
    src = path.read_text(encoding="utf-8", errors="replace")
    blocks = _split_main_blocks(src)

    cases: list[TestCase] = []
    for b in blocks:
        name_m = re.search(r'const\s+std::string\s+name\s*=\s*"([^"]+)"\s*;', b)
        if not name_m:
            continue
        name = name_m.group(1)

        if "translator::translatePythonToCpp" in b:
            direction = "py_to_cpp"
            input_language = "Python"
            output_language = "C++"
            input_code = _extract_assigned_string(b, "py") or ""
        elif "translator::translateCppToPython" in b:
            direction = "cpp_to_py"
            input_language = "C++"
            output_language = "Python"
            input_code = _extract_assigned_string(b, "cpp") or ""
        elif "app_logic::" in b:
            direction = "app"
            input_language = "Состояние приложения"
            output_language = "Состояние приложения"
            input_code = b.strip()
        else:
            continue

        expectations: list[Expectation] = []
        for line in b.splitlines():
            if "requireContains(" in line:
                needle = _extract_string_arg(line)
                if needle is not None:
                    expectations.append(Expectation("contains", needle))
            elif "requireNotContains(" in line:
                needle = _extract_string_arg(line)
                if needle is not None:
                    expectations.append(Expectation("not_contains", needle))
            elif "requireThrow(" in line:
                expectations.append(Expectation("throws", "Должно выбросить исключение"))
            elif "requireNoThrow(" in line:
                expectations.append(Expectation("no_throw", "Не должно выбрасывать исключение"))

        cases.append(
            TestCase(
                name=name,
                direction=direction,
                input_language=input_language,
                output_language=output_language,
                input_code=input_code.strip(),
                expectations=expectations,
            )
        )

    return cases


def _add_code_paragraph(doc, code: str) -> None:
    from docx.shared import Pt

    p = doc.add_paragraph()
    run = p.add_run(code)
    run.font.name = "Consolas"
    run.font.size = Pt(9)


@dataclass
class ActualResult:
    ok: bool
    stdout: str
    stderr: str


@dataclass
class BuildInfo:
    exe: Optional[Path]
    env: dict[str, str]
    error: str


def _guess_gpp_paths() -> list[Path]:
    candidates: list[Path] = []
    for root in (Path("D:/msys64"), Path("C:/msys64")):
        candidates.append(root / "mingw64" / "bin" / "g++.exe")
    for root in (Path("C:/Qt/Tools"), Path("D:/Qt/Tools")):
        if root.exists():
            candidates.extend(root.glob("mingw*/bin/g++.exe"))
    return candidates


def _resolve_gpp() -> tuple[Optional[Path], Optional[Path]]:
    which = shutil.which("g++")
    if which:
        p = Path(which)
        return p, p.parent

    for env_name in ("GPP", "CXX"):
        v = (Path(os.environ[env_name]) if env_name in os.environ else None)  # type: ignore[name-defined]
        if v and v.exists():
            return v, v.parent

    for p in _guess_gpp_paths():
        if p.exists():
            return p, p.parent

    return None, None


def _with_mingw_on_path(env: dict[str, str], mingw_bin: Optional[Path]) -> dict[str, str]:
    if mingw_bin is None:
        return env
    path = env.get("PATH", "")
    parts = path.split(";") if path else []
    if str(mingw_bin) not in parts:
        env = dict(env)
        env["PATH"] = str(mingw_bin) + (";" + path if path else "")
    return env


def _build_cli(repo_root: Path) -> BuildInfo:
    out_dir = repo_root / "build_docx"
    out_dir.mkdir(parents=True, exist_ok=True)
    exe = out_dir / "translator_cli.exe"

    cli_src = repo_root / "tools" / "translator_cli.cpp"
    translator_cpp = repo_root / "Translator.cpp"
    translator_hpp = repo_root / "Translator.hpp"
    app_logic_cpp = repo_root / "AppLogic.cpp"
    app_logic_hpp = repo_root / "AppLogic.hpp"

    def is_stale() -> bool:
        if not exe.exists():
            return True
        exe_mtime = exe.stat().st_mtime
        for f in (cli_src, translator_cpp, translator_hpp, app_logic_cpp, app_logic_hpp):
            if f.exists() and f.stat().st_mtime > exe_mtime:
                return True
        return False

    gpp, mingw_bin = _resolve_gpp()
    base_env = _with_mingw_on_path(dict(os.environ), mingw_bin)  # type: ignore[name-defined]

    if not is_stale():
        return BuildInfo(exe=exe, env=base_env, error="")

    try:
        if gpp is None:
            return BuildInfo(
                exe=None,
                env=base_env,
                error="Не найден компилятор g++. Добавь MinGW/MSYS2 в PATH (например: D:\\msys64\\mingw64\\bin).",
            )

        cmd = [
            str(gpp),
            "-std=gnu++17",
            "-I.",
            str(cli_src),
            str(translator_cpp),
            str(app_logic_cpp),
            "-o",
            str(exe),
        ]
        p = subprocess.run(
            cmd,
            cwd=str(repo_root),
            check=True,
            capture_output=True,
            text=True,
            env=base_env,
        )
        _ = p
        return BuildInfo(exe=exe, env=base_env, error="")
    except subprocess.CalledProcessError as ex:
        details = []
        details.append("Не удалось собрать CLI.")
        details.append("Команда: " + " ".join(ex.cmd) if isinstance(ex.cmd, list) else "Команда: (unknown)")
        if ex.stdout:
            details.append("stdout:\n" + ex.stdout.strip())
        if ex.stderr:
            details.append("stderr:\n" + ex.stderr.strip())
        return BuildInfo(exe=None, env=base_env, error="\n".join(details))


def _run_translation(build: BuildInfo, direction: str, input_code: str, test_name: str) -> ActualResult:
    if build.exe is None:
        return ActualResult(ok=False, stdout="", stderr=build.error or "CLI не собран")

    try:
        if direction == "py_to_cpp":
            p = subprocess.run(
                [str(build.exe), "py2cpp"],
                input=input_code,
                cwd=str(build.exe.parent),
                capture_output=True,
                text=True,
                env=build.env,
            )
            return ActualResult(ok=p.returncode == 0, stdout=p.stdout, stderr=p.stderr.strip())

        if direction == "cpp_to_py":
            p = subprocess.run(
                [str(build.exe), "cpp2py"],
                input=input_code,
                cwd=str(build.exe.parent),
                capture_output=True,
                text=True,
                env=build.env,
            )
            return ActualResult(ok=p.returncode == 0, stdout=p.stdout, stderr=p.stderr.strip())

        if direction == "app":
            p = subprocess.run(
                [str(build.exe), "app", test_name],
                cwd=str(build.exe.parent),
                capture_output=True,
                text=True,
                env=build.env,
            )
            return ActualResult(ok=p.returncode == 0, stdout=p.stdout, stderr=p.stderr.strip())

        return ActualResult(ok=True, stdout="N/A", stderr="")
    except OSError as ex:
        return ActualResult(ok=False, stdout="", stderr=str(ex))


def _format_expected(expectations: list[Expectation]) -> str:
    if not expectations:
        return "(нет проверок)"
    lines: list[str] = []
    for ex in expectations:
        if ex.kind == "contains":
            lines.append("Должно содержать: " + ex.text)
        elif ex.kind == "not_contains":
            lines.append("Не должно содержать: " + ex.text)
        else:
            lines.append(ex.text)
    return "\n".join(lines)


def _format_actual(res: ActualResult) -> str:
    if res.ok:
        return res.stdout.strip() if res.stdout.strip() else "(пустой вывод)"
    if res.stderr:
        return "ОШИБКА:\n" + res.stderr
    return "(ошибка без текста)"


def _add_tests_table(doc, title: str, cases: Iterable[TestCase], build: BuildInfo) -> None:
    doc.add_heading(title, level=2)
    table = doc.add_table(rows=1, cols=4)
    table.style = "Table Grid"
    hdr = table.rows[0].cells
    hdr[0].text = "№"
    hdr[1].text = "Входные данные"
    hdr[2].text = "Ожидаемые выходные данные"
    hdr[3].text = "Фактические выходные данные"

    for idx, tc in enumerate(cases, start=1):
        actual = _run_translation(build, tc.direction, tc.input_code, tc.name)
        row = table.add_row().cells
        row[0].text = str(idx)
        row[1].text = f"{tc.input_language} -> {tc.output_language}\nТест: {tc.name}"
        if tc.input_code:
            row[1].text += "\n\n" + tc.input_code

        row[2].text = _format_expected(tc.expectations)
        row[3].text = _format_actual(actual)


def generate_docx(repo_root: Path, out_path: Path) -> None:
    from docx import Document

    readme = (repo_root / "README.md").read_text(encoding="utf-8", errors="replace")
    tests_path = repo_root / "translator_tests.cpp"

    cases = parse_test_cases(tests_path)
    py_to_cpp = [c for c in cases if c.direction == "py_to_cpp"]
    cpp_to_py = [c for c in cases if c.direction == "cpp_to_py"]
    app_cases = [c for c in cases if c.direction == "app"]

    build = _build_cli(repo_root)

    doc = Document()
    doc.add_heading("Translatorr — документация", level=1)

    doc.add_paragraph(
        "Translatorr — десктоп‑приложение на C++/Qt Widgets для двунаправленной трансляции упрощённого Python и C++."
    )

    doc.add_heading("Описание", level=2)
    doc.add_paragraph(
        "Ниже приведена краткая информация о возможностях, принципах работы парсера/генератора и набор тестов."
    )

    doc.add_heading("Информация о приложении (из README)", level=2)
    _add_code_paragraph(doc, readme)

    doc.add_heading("Структура проекта", level=2)
    doc.add_paragraph("Основные файлы:")
    for item in [
        "Translator.hpp / Translator.cpp — парсер и генераторы (Python<->C++)",
        "AppLogic.hpp / AppLogic.cpp — логика GUI (свап языков и текста)",
        "main.cpp / mainwindow.* — Qt Widgets GUI",
        "translator_tests.cpp — юнит‑тесты",
        "test.md — список тест‑кейсов",
    ]:
        doc.add_paragraph(item, style="List Bullet")

    doc.add_heading("Тесты (из translator_tests.cpp)", level=1)
    doc.add_paragraph("Формат: номер, входные данные, ожидаемые и фактические выходные данные.")

    _add_tests_table(doc, "Python -> C++", py_to_cpp, build)
    _add_tests_table(doc, "C++ -> Python", cpp_to_py, build)
    if app_cases:
        _add_tests_table(doc, "Логика приложения (AppLogic)", app_cases, build)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = out_path.with_suffix(".tmp.docx")
    doc.save(tmp_path)
    try:
        tmp_path.replace(out_path)
    except PermissionError:
        alt = out_path.with_name(out_path.stem + "_new" + out_path.suffix)
        tmp_path.replace(alt)


def main() -> int:
    repo_root = Path(__file__).resolve().parents[1]
    out_path = repo_root / "docs" / "Translatorr.docx"
    generate_docx(repo_root, out_path)
    print(f"OK: {out_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
