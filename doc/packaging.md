# ResidueComp 构建与分发

`pyproject.toml` 管理发行名、动态版本规则、Python 依赖及源码包清单。`scikit-build-core` 打包 `residuecomp/`，CMake 安装 `residuecomp._core`，独立的 `rescomp_benchmark` 只用于 C++ 开发。Python wheel 默认不构建命令行程序。构建步骤从项目根目录执行，导入检查从源码树外执行。

## 自动日历版本与正式发布

`tools/calver.py` 按北京时间生成 `YYYY.M.D`，同日已有发布标签时生成 `.1`、`.2` 等后缀。`setuptools-scm` 从标签解析版本，源码包的 `PKG-INFO` 固定同一个版本，构建 wheel 时无需 Git 历史。发布前在已推送的干净提交上执行以下命令。

```bash
git fetch origin --tags
version=$(python tools/calver.py)
git tag "v$version"
git push origin "refs/tags/v$version"
```

推送版本标签会触发 `.github/workflows/publish.yml`。工作流核对标签和动态版本，只在正式 PyPI 明确返回该版本不存在时构建。上传前后分别核对文件名、大小和 SHA256。手动运行须选择对应标签，默认只构建。

## 普通构建

在提供 Python 3.10 或更新版本、C++20 和 OpenMP 的环境中安装 `build`，执行以下命令。

```bash
python -m build
```

`dist/` 中包含源码包和从该源码包重新构建的本机 wheel。安装本机 wheel 需要系统或环境提供相容的 C++ 与 OpenMP 运行库。源码包包含算法和测评说明，原始日志仅保留在项目目录中。

## Linux x86-64 二进制包

首次本地构建使用 CPython 3.12、GCC 13.3、CMake 3.29.4、Ninja、scikit-build-core 1.2.1 和 pybind11 3.1.0。使用 glibc 2.17 兼容工具链，静态链接 libstdc++，隐藏静态库符号，通过 `auditwheel` 把 `libgomp` 放入 wheel。以下命令假定 `CXX` 是已配置的 GNU C++ 编译器，环境中已有 `build`、`auditwheel` 和 `patchelf`。使用干净的产物目录，避免通配符选中旧版本。构建环境的编译选项中应移除 `-march=native` 等本机限定参数。

```bash
LDFLAGS='-static-libstdc++ -Wl,--exclude-libs,ALL' python -m build
auditwheel show dist/*-linux_x86_64.whl
gomp_dir=$(dirname "$(realpath "$("$CXX" -print-file-name=libgomp.so)")")
LD_LIBRARY_PATH="$gomp_dir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    auditwheel repair --plat manylinux_2_17_x86_64 --wheel-dir wheelhouse dist/*-linux_x86_64.whl
auditwheel show wheelhouse/*.whl
```

平台兼容性以 `auditwheel show` 实际审计为准。在对应的临时环境中用 `python -m pip install wheelhouse/*.whl` 安装。切换到源码树外，确认 Python 和原生扩展均从该环境的 `site-packages` 加载。

```bash
python -c "import residuecomp, residuecomp._core; print(residuecomp.__file__, residuecomp._core.__file__)"
```

## 可编辑安装

先在开发环境安装 `pyproject.toml` 中的构建依赖、CMake 和 Ninja。运行 `python -m pip install --no-build-isolation -e .`。Python 代码直接映射到源码目录，C++ 构建缓存与扩展安装目录分别在 `build/scikit/editable/` 和 `build/scikit-install/`。多个环境共用同一个源码目录和 Python ABI 时，请分别指定 `-Cbuild-dir=...` 和 `-Ceditable.rebuild-dir=...`，避免覆盖。

普通导入不会编译。修改已有 C++ 文件后，在独立进程手动重建。

```bash
python -c "from importlib.util import find_spec; find_spec('residuecomp').loader.rebuild()"
```

重启已加载扩展的 Python 或 Jupyter 内核。新增文件或更改元数据、安装规则时重新执行可编辑安装。共享文件系统上如出现无修改却重新链接，可查看 `ninja -n -d explain` 输出，核对构建机和文件系统的时间戳。开始并行作业前统一完成构建。
