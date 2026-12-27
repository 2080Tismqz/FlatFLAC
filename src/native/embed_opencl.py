"""Regenerate the OpenCL header after changes to dag_rd_gpu.cl."""
from pathlib import Path
directory = Path(__file__).resolve().parent
src = (directory / "dag_rd_gpu.cl").read_text(encoding="utf-8").encode("utf-8")
header = ("#pragma once\nstatic const char g_dag_rd_ocl_src[] = {" +
          ",".join(map(str, src)) + ",0};\n" +
          f"static const size_t g_dag_rd_ocl_src_len = {len(src)}u;\n")
(directory / "dag_rd_ocl_src.h").write_text(header, encoding="ascii", newline="\n")
