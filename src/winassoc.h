#pragma once

// Windows only: makes .omasheet files (shared characters) open in this
// Omasheet.exe when double-clicked, for this user, in HKEY_CURRENT_USER.
// Done at each start, so the folder can be moved; nothing is written when
// it's already right.
void registerFileType();
