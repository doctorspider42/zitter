// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// The files Zitter shows in a tab, by extension, with the kind of view each needs.

#ifndef CHROMIUM_PROTOTYPE_PREVIEW_FILES_H_
#define CHROMIUM_PROTOTYPE_PREVIEW_FILES_H_

#include <string>
#include <string_view>

#include "base/containers/fixed_flat_map.h"
#include "base/containers/fixed_flat_set.h"
#include "base/files/file_path.h"
#include "base/strings/string_util.h"

namespace zitter::prototype {

inline constexpr auto kPreviewKinds =
    base::MakeFixedFlatMap<std::string_view, std::string_view>({
        {"json", "json"}, {"jsonl", "json"}, {"ndjson", "json"}, {"geojson", "json"},
        {"webmanifest", "json"}, {"ipynb", "json"},
        {"csv", "csv"}, {"tsv", "csv"}, {"tab", "csv"},
        {"md", "markdown"}, {"markdown", "markdown"}, {"mdown", "markdown"}, {"mkd", "markdown"},
        {"xlsx", "xlsx"}, {"xlsm", "xlsx"}, {"xltx", "xlsx"}, {"ods", "ods"},
        {"docx", "docx"}, {"docm", "docx"}, {"dotx", "docx"},
        {"pptx", "pptx"}, {"pptm", "pptx"}, {"ppsx", "pptx"}, {"potx", "pptx"},
        {"zip", "zip"},
        {"mp3", "audio"}, {"m4a", "audio"}, {"aac", "audio"}, {"flac", "audio"}, {"wav", "audio"},
        {"ogg", "audio"}, {"oga", "audio"}, {"opus", "audio"},
        {"mov", "video"}, {"mkv", "video"},
        {"js", "code"}, {"mjs", "code"}, {"cjs", "code"}, {"jsx", "code"}, {"ts", "code"},
        {"tsx", "code"}, {"vue", "code"}, {"svelte", "code"}, {"css", "code"}, {"scss", "code"},
        {"less", "code"}, {"py", "code"}, {"rs", "code"}, {"go", "code"}, {"c", "code"},
        {"h", "code"}, {"cc", "code"}, {"cpp", "code"}, {"hpp", "code"}, {"m", "code"},
        {"mm", "code"}, {"java", "code"}, {"kt", "code"}, {"kts", "code"}, {"cs", "code"},
        {"swift", "code"}, {"scala", "code"}, {"dart", "code"}, {"php", "code"}, {"rb", "code"},
        {"lua", "code"}, {"pl", "code"}, {"r", "code"}, {"sh", "code"}, {"bash", "code"},
        {"zsh", "code"}, {"fish", "code"}, {"ps1", "code"}, {"bat", "code"}, {"cmd", "code"},
        {"sql", "code"}, {"proto", "code"}, {"gradle", "code"}, {"cmake", "code"}, {"gn", "code"},
        {"gni", "code"}, {"tf", "code"}, {"yaml", "code"}, {"yml", "code"}, {"toml", "code"},
        {"ini", "code"}, {"cfg", "code"}, {"conf", "code"}, {"properties", "code"},
        {"env", "code"}, {"diff", "code"}, {"patch", "code"},
    });

// Files the engine itself shows, besides HTML and PDF.
inline constexpr auto kNativeViewFiles = base::MakeFixedFlatSet<std::string_view>(
    {"txt", "log", "xml", "svg", "png", "jpg", "jpeg", "gif", "webp", "avif", "bmp", "ico",
     "mp4", "m4v", "webm", "ogv"});

// "" when `path` needs no view of its own.
inline std::string_view PreviewKind(const base::FilePath& path) {
  const auto extension = base::ToLowerASCII(path.FinalExtension());
  if (extension.empty())
    return {};
  const auto found = kPreviewKinds.find(base::FilePath(extension.substr(1)).AsUTF8Unsafe());
  return found == kPreviewKinds.end() ? std::string_view() : found->second;
}

inline bool OpensInTab(const base::FilePath& path) {
  const auto extension = base::ToLowerASCII(path.FinalExtension());
  return !PreviewKind(path).empty() ||
         (!extension.empty() &&
          (extension == FILE_PATH_LITERAL(".pdf") ||
           kNativeViewFiles.contains(base::FilePath(extension.substr(1)).AsUTF8Unsafe())));
}

}  // namespace zitter::prototype

#endif  // CHROMIUM_PROTOTYPE_PREVIEW_FILES_H_
