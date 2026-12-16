# 依赖源覆盖与可复现性

依赖归档来自 `scripts/sources.lock.json`，由 `fetch_deps.py` 逐个校验哈希。`scripts/dependency-overrides/manifest.json` 记录覆盖文件的原始和修改后内容哈希。文本哈希将 CRLF 标准化为 LF。

这些覆盖最初整理自0.3.9开发环境，后续按清单维护，保留原版权/许可证头，包括libdatachannel、libjuice、usrsctp及libSRTP构建适配。不要把所有文件统称为MPL：每份文件按自身原有许可。

`patch_deps.py` 在写入前检查锁定归档标记、覆盖文件哈希及目标文件哈希。清单认可原始版本、当前覆盖版本和明确列出的前一覆盖版本。遇到未知哈希时中止。再次执行应显示 `applied 0 files`。

公开前已在干净归档上执行并检查重复运行，所有覆盖与实际开发源规范化后一致。此验证证明源文件复现，不等于全新系统上端到端编译或网络互通都已验证。
