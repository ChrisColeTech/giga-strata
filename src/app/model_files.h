#pragma once

#include "common/result.h"

#include <QString>

// Removes a model's files for the Models table's Delete (04 section 2.2): every shard of a GGUF,
// or, for an MLX model (docs/08 section 3), its whole folder, which goes to the Trash so a wrong
// click can be undone in Finder. The error is the sentence the table shows.
class ModelFiles {
public:
    static Result<void> remove(const QString &path);
};
