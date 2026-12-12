"""Jupyter configuration of `pixi run lab`, added by dev/lab.sh.

Saving a notebook of notebooks/ leaves out what running it changes, so that
only edits to its cells show up in Git. The outputs stay on screen until the
notebook is closed or reloaded.
"""

import warnings
from pathlib import Path

c = get_config()  # noqa: F821

NOTEBOOKS = Path(__file__).resolve().parents[2] / "notebooks"

# The same whichever R version or frontend ran the notebook.
NOTEBOOK_METADATA = {
    "kernelspec": {"display_name": "R (xr)", "language": "R", "name": "xr"},
    "language_info": {
        "file_extension": ".R",
        "mimetype": "text/x-R",
        "name": "R",
    },
}

# Cell metadata that records how a cell was run or displayed.
TRANSIENT_CELL_METADATA = ("collapsed", "execution", "scrolled", "trusted")


def leave_out_execution(model, path, contents_manager, **kwargs):
    # `path` is relative to the directory JupyterLab serves, which depends on
    # how it was started.
    file = Path(contents_manager.root_dir, path.strip("/")).resolve()
    if model["type"] != "notebook" or NOTEBOOKS not in file.parents:
        return

    notebook = model["content"]
    if notebook["metadata"].get("kernelspec", {}).get("name") == "xr":
        notebook["metadata"].update(NOTEBOOK_METADATA)
    notebook["metadata"].pop("widgets", None)

    for cell in notebook["cells"]:
        for key in TRANSIENT_CELL_METADATA:
            cell["metadata"].pop(key, None)
        if cell["cell_type"] == "code":
            cell["outputs"] = []
            cell["execution_count"] = None


# JupyterLab loads this file twice, and warns that the hook replaces itself.
warnings.filterwarnings("ignore", message="Overriding existing pre_save_hook")

c.FileContentsManager.pre_save_hook = leave_out_execution
