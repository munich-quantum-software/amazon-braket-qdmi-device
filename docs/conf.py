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

import subprocess
from importlib.metadata import version as package_version
from pathlib import Path
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from sphinx.application import Sphinx
    from sphinx.config import Config

project = "Amazon Braket QDMI Device"
author = "Munich Quantum Software Company GmbH"
project_copyright = "2025 - 2026 Munich Quantum Software Company GmbH"
repository = "https://github.com/munich-quantum-software/amazon-braket-qdmi-device/"
version = package_version("amazon-braket-qdmi")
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
exclude_patterns = [
    "_build",
    "_static/README.md",
    "**.ipynb_checkpoints",
    "**.jupyter_cache",
    "**.jupyter_execute",
    "Thumbs.db",
    ".DS_Store",
]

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

# MQT Core indexes QDMIDevice under its implementation module.
nitpick_ignore = [("py:obj", "mqt.core.plugins.pennylane.QDMIDevice")]

html_theme = "furo"
html_static_path = ["_static"] if Path(__file__).with_name("_static").is_dir() else []
html_extra_path = ["../build/docs-api/doxygen"]
html_theme_options = {
    "source_repository": repository,
    "source_branch": "main",
    "source_directory": "docs/",
    "navigation_with_keys": True,
}

copybutton_prompt_text = r"(?:\(\.?venv\) )?(?:\[.*\] )?\$ "
copybutton_prompt_is_regexp = True
copybutton_line_continuation_character = "\\"


def build_native_api(_app: Sphinx, _config: Config) -> None:
    """Generate the Doxygen HTML copied into the Sphinx site."""
    root = Path(__file__).resolve().parents[1]
    build = root / "build" / "docs-api"
    configure = ["-S", str(root), "-B", str(build), "-DBUILD_QDMI_DEVICE_DOCS=ON"]
    generate = ["--build", str(build), "--target", "qdmi-device-docs"]
    for args in (configure, generate):
        subprocess.run(["cmake", *args], check=True)  # ruff: ignore[subprocess-without-shell-equals-true, start-process-with-partial-path]


def setup(app: Sphinx) -> None:
    """Build the native API before Sphinx copies the generated files."""
    app.connect("config-inited", build_native_api)
