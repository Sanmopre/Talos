"""What MkDocs does besides, for the documentation site."""
import re
import struct
from pathlib import Path

from mkdocs.exceptions import PluginError
from mkdocs.structure.files import File

ROOT = Path(__file__).resolve().parents[2]
# The font and the logo are the files of the app itself.
SHARED = {'assets/manrope.woff2': 'web/vendor/talos-style/manrope.woff2', 'assets/logo.svg': 'web/logo.svg', 'assets/icon.svg': 'web/icon.svg'}


def on_files(files, config):
    for uri, source in SHARED.items():
        files.append(File.generated(config, uri, abs_src_path=str(ROOT / source)))
    return files


def on_page_markdown(markdown, page, config, files):
    """Links from docs/ to the rest of the repository work on GitHub as they are. Here they have to go to GitHub."""
    def to_github(match):
        path, anchor = match[1], match[2] or ''
        target = ROOT / path
        if not target.exists():
            raise PluginError(f'{page.file.src_uri} links to {path}, which is not in the repository')
        return f"]({config.repo_url.rstrip('/')}/{'tree' if target.is_dir() else 'blob'}/main/{path}{anchor})"
    return re.sub(r'\]\(\.\./([^)#\s]+)(#[^)\s]*)?\)', to_github, markdown)


def size(path):
    """Width and height of a JPEG or GIF, so that the page does not jump while its pictures load."""
    data = path.read_bytes()
    if data[:3] == b'GIF':
        return struct.unpack('<HH', data[6:10])
    at = 2
    while at < len(data):
        marker, length = data[at + 1], struct.unpack('>H', data[at + 2:at + 4])[0]
        if 0xC0 <= marker <= 0xC3:
            return struct.unpack('>HH', data[at + 5:at + 9])[::-1]
        at += 2 + length
    raise PluginError(f'{path} has no size')


def on_page_content(html, page, config, files):
    """A picture on a line of its own becomes a figure. Its title is the text below it."""
    def figure(match):
        tag = match[1]
        source = re.search(r'src="([^"]+)"', tag)[1]
        title = re.search(r'title="([^"]*)"', tag)
        width, height = size(ROOT / 'docs' / 'images' / Path(source).name)
        tag = re.sub(r' title="[^"]*"', '', tag).replace('<img', f'<img loading="lazy" width="{width}" height="{height}"', 1)
        caption = f'<figcaption>{title[1]}</figcaption>' if title else ''
        small = ' class="small"' if width < 700 else ''
        return f'<figure{small}><a href="{source}" class="zoom">{tag}</a>{caption}</figure>'
    return re.sub(r'<p>(<img [^>]*src="[^"]*images/[^>]*>)</p>', figure, html)
