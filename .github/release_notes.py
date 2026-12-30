"""从 VERSION.md 提取指定版本，供 GitHub Release 使用。"""
import re
import sys
from pathlib import Path


def extract(markdown, tag, repository):
    if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag):
        raise ValueError(f"Invalid release tag: {tag}")
    headings = list(re.finditer(r"^#{1,3} +(.+)$", markdown, re.M))
    titles = {tag[1:], tag[1:] + "（未发布）"}
    matches = [i for i, h in enumerate(headings)
               if h[0].startswith("### ") and h[1].strip() in titles]
    if len(matches) != 1:
        raise ValueError(f"Expected exactly one VERSION.md section for {tag}")
    i = matches[0]
    end = headings[i + 1].start() if i + 1 < len(headings) else len(markdown)
    body = markdown[headings[i].end():end].strip()
    if not body:
        raise ValueError(f"Empty release notes for {tag}")
    # 发布页中的仓库相对链接应指向发布标签下的文件。
    base = f"https://github.com/{repository}/blob/{tag}/"
    return re.sub(r"\]\((?![a-zA-Z][\w+.-]*:|/|#)([^)]+)\)",
                  lambda m: "](" + base + m[1] + ")", body)


if __name__ == "__main__":
    print(extract(Path("VERSION.md").read_text(encoding="utf-8"), *sys.argv[1:]))
