"""Rebase repository links when Doxygen puts the VRX and Work pages in one directory."""

import os
from pathlib import Path
import re
import sys

source = Path(sys.argv[1])
package = Path(__file__).resolve().parent
output = Path("docs/vrx-doxygen/html")


def repository_link(match):
    label, url = match.groups()
    path, separator, anchor = url.partition("#")
    target = (source.parent / path).resolve(strict=True)
    # Doxygen generates its own URLs for the package pages and their sections.
    if target.suffix == ".md" and target.is_relative_to(package):
        return match.group()
    relative = os.path.relpath(target, output)
    return f'<a href="{relative}{separator}{anchor}">{label}</a>'


links = r"\[([^\[\]]+)\]\((?!#|[a-z]+:)([^)\s]+)\)"
print(re.sub(links, repository_link, source.read_text()), end="")
