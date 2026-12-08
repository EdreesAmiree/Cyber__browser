#pragma once

namespace aegis {

// Side-panel pages. Defined in their own header to avoid include cycles
// between BrowserWindow, AddressBar and SidePanel.
enum class PanelPage {
    None,
    Security,
    Network,
    Inspector,
    Downloads,
    History,
    Bookmarks,
    Settings,
    Diagnostics
};

} // namespace aegis
