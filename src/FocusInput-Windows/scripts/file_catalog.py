"""Local file catalog restricted to user configured roots."""

from __future__ import annotations

import os
from pathlib import Path


def normalize_roots(lines: str) -> list[Path]:
    roots: list[Path] = []
    for line in lines.splitlines():
        value = line.strip().strip('"')
        if not value:
            continue
        path = Path(value).expanduser()
        if not path.is_dir():
            raise ValueError(f"目录不存在或无法访问：{value}")
        path = path.resolve()
        if path not in roots:
            roots.append(path)
    return roots


def scan(roots: list[Path]) -> tuple[list[Path], list[str]]:
    files: list[Path] = []
    errors: list[str] = []

    def onerror(error: OSError) -> None:
        errors.append(str(error))

    for root in roots:
        for directory, folders, names in os.walk(root, onerror=onerror, followlinks=False):
            folders[:] = [name for name in folders if not Path(directory, name).is_symlink()]
            for name in names:
                path = Path(directory, name)
                if not path.is_symlink():
                    files.append(path)
    return files, errors


def file_type(path: Path) -> str:
    suffix = path.suffix.lower()
    if suffix in {'.pdf'}:
        return 'PDF'
    if suffix in {'.txt', '.md', '.rtf', '.doc', '.docx', '.odt'}:
        return '文档'
    if suffix in {'.jpg', '.jpeg', '.png', '.gif', '.webp', '.bmp', '.svg'}:
        return '图片'
    if suffix in {'.mp3', '.wav', '.flac', '.aac', '.m4a', '.ogg'}:
        return '音频'
    if suffix in {'.mp4', '.mkv', '.mov', '.avi', '.webm'}:
        return '视频'
    if suffix in {'.zip', '.7z', '.rar', '.tar', '.gz'}:
        return '压缩包'
    return '其他'
