// SPDX-License-Identifier: MIT
#pragma once
#include <QLabel>
// Compiled by the plugin smoke check, never linked into the host executable.
class LiveCounter final : public QLabel {
public:
    LiveCounter() { setObjectName("independentCounter"); }
};
