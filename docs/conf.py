# Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
# All rights reserved.
#
# Licensed under the Apache License v2.0 with LLVM Exceptions (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# https://llvm.org/LICENSE.txt
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
# WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See the
# License for the specific language governing permissions and limitations under
# the License.
#
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Sphinx configuration."""

from __future__ import annotations

import shutil
import subprocess
from importlib.metadata import distribution
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import TYPE_CHECKING
from urllib.request import urlopen

if TYPE_CHECKING:
    from sphinx.application import Sphinx

project = "Amazon Braket QDMI Device"
author = "Munich Quantum Software Company GmbH"
project_copyright = "2025 - 2026 Munich Quantum Software Company GmbH"
repository = "https://github.com/munich-quantum-software/amazon-braket-qdmi-device/"
package = distribution("amazon-braket-qdmi")
version = package.version
device_include = Path(package.locate_file("amazon/braket/qdmi/data/include"))
device_export = "AMAZON_BRAKET_QDMI_EXPORT"
release = version.split("+", maxsplit=1)[0]
language = "en"
nitpicky = True

extensions = [
    "autoapi.extension",
    "myst_nb",
    "sphinx_copybutton",
    "sphinx_design",
    "sphinx.ext.intersphinx",
    "sphinx.ext.napoleon",
]

source_suffix = [".rst", ".md"]
exclude_patterns = ["_build", "_static/README.md", ".ipynb_checkpoints", "**/.ipynb_checkpoints"]

myst_enable_extensions = [
    "amsmath",
    "colon_fence",
    "deflist",
    "dollarmath",
    "substitution",
]
myst_heading_anchors = 3
myst_substitutions = {"version": version}

nb_execution_mode = "force"
nb_execution_raise_on_error = True
nb_execution_show_tb = True
nb_execution_timeout = 360

autoapi_dirs = ["../python/amazon"]
autoapi_root = "python-api"
autoapi_python_use_implicit_namespaces = True
autoapi_add_toctree_entry = False
autoapi_ignore = ["*/__main__.py", "*/_version.py"]
autoapi_options = ["members", "imported-members", "show-inheritance", "show-module-summary", "undoc-members"]

add_module_names = False
toc_object_entries_show_parents = "hide"
python_use_unqualified_type_names = True
napoleon_numpy_docstring = False

intersphinx_mapping = {
    "python": ("https://docs.python.org/3", None),
    "mqt-core": ("https://mqt.readthedocs.io/projects/core/stable", None),
}

html_theme = "furo"
html_static_path = ["_static"] if Path(__file__).with_name("_static").is_dir() else []
html_theme_options = {
    "source_repository": repository,
    "source_branch": "main",
    "source_directory": "docs/",
    "navigation_with_keys": True,
}

copybutton_prompt_text = r"(?:\(\.?venv\) )?(?:\[.*\] )?\$ "
copybutton_prompt_is_regexp = True
copybutton_line_continuation_character = "\\"


def build_c_cpp_api(app: Sphinx) -> None:
    """Generate the C/C++ API reference from the installed headers.

    Raises:
        FileNotFoundError: If Doxygen is missing from PATH.
    """
    if app.builder.format != "html" or app.tags.has("sphinx_llm_markdown"):
        return

    doxygen = shutil.which("doxygen")
    if doxygen is None:
        msg = "Doxygen is required to build the C/C++ API reference"
        raise FileNotFoundError(msg)

    source = Path(app.srcdir)
    output = Path(app.outdir)
    qdmi_docs = "https://munich-quantum-software-stack.github.io/QDMI/v1.4.0/"
    with TemporaryDirectory(dir=output) as temporary:
        build = Path(temporary)
        tagfile = build / "qdmi.tag"
        with urlopen(f"{qdmi_docs}qdmi.tag", timeout=30) as response:  # ruff: ignore[suspicious-url-open-usage]
            tagfile.write_bytes(response.read())

        doxyfile = (source / "Doxyfile").read_text(encoding="utf-8")
        doxyfile += (
            f'\nPROJECT_NAME = "{project}"\n'
            f'INPUT = "{device_include.as_posix()}"\n'
            f'STRIP_FROM_PATH = "{device_include.as_posix()}"\n'
            f'OUTPUT_DIRECTORY = "{build.as_posix()}"\n'
            f"PREDEFINED = {device_export}=\n"
            f'TAGFILES = "{tagfile.as_posix()}={qdmi_docs}"\n'
        )
        subprocess.run([doxygen, "-"], cwd=source, input=doxyfile, text=True, check=True)  # ruff: ignore[subprocess-without-shell-equals-true]

        destination = output / "cpp"
        if destination.exists():
            shutil.rmtree(destination)
        (build / "cpp").rename(destination)


def setup(app: Sphinx) -> None:
    """Build the C/C++ API alongside the Sphinx site."""
    app.connect("builder-inited", build_c_cpp_api)
