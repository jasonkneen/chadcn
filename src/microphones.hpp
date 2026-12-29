// SPDX-License-Identifier: MIT
#pragma once

// The computer's microphones. Internal: include this from src/ only.
//
// Only macOS is implemented, where listing devices needs no permission. Elsewhere the list is
// empty and the application supplies one with MicSelector::setDevices().

#include <shadcn/ai_elements_ext.hpp>

namespace shadcn::detail {

class Microphones final : public QObject {
    Q_OBJECT
public:
    static Microphones& instance();
    [[nodiscard]] static QList<Microphone> list();
signals:
    /// Emitted on the system's own thread, so receivers must be QObjects.
    void changed();

private:
    Microphones();
};

} // namespace shadcn::detail
