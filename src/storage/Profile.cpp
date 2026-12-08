#include "Profile.h"

#include <windows.h>
#include <shlobj.h>
#include <wincrypt.h>

#include <vector>

#include "../util/WinUtil.h"

namespace aegis {

bool Profile::init() {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path))) return false;
    std::wstring base(path);
    CoTaskMemFree(path);
    dir_ = win::toUtf8(base) + "\\AEGIS\\Profile";
    win::ensureDirUtf8(dir_);
    win::ensureDirUtf8(dir_ + "\\EBWebView");
    return true;
}

std::string Profile::privateDataDir() const {
    wchar_t tmp[MAX_PATH]{};
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    if (!n || n >= MAX_PATH) return {};
    GUID guid{};
    wchar_t id[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, id, 40)) return {};
    return win::toUtf8(std::wstring(tmp, n) + L"AEGIS-Private-" + id);
}

std::string Profile::defaultDownloadDir() const {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &path))) return "";
    std::wstring base(path);
    CoTaskMemFree(path);
    return win::toUtf8(base);
}

bool Profile::dpapiProtect(const std::string& plain, std::string& out) const {
    DATA_BLOB in{ static_cast<DWORD>(plain.size()),
                  reinterpret_cast<BYTE*>(const_cast<char*>(plain.data())) };
    DATA_BLOB blob{};
    if (!CryptProtectData(&in, L"AEGIS", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &blob))
        return false;
    DWORD chars = 0;
    CryptBinaryToStringA(blob.pbData, blob.cbData, CRYPT_STRING_BASE64, nullptr, &chars);
    std::string b64(chars, '\0');
    CryptBinaryToStringA(blob.pbData, blob.cbData, CRYPT_STRING_BASE64, b64.data(), &chars);
    LocalFree(blob.pbData);
    b64.resize(chars - 1); // exclude NUL terminator
    out = b64;
    return true;
}

bool Profile::dpapiUnprotect(const std::string& cipher, std::string& out) const {
    DWORD bytes = 0;
    if (!CryptStringToBinaryA(cipher.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &bytes,
                              nullptr, nullptr))
        return false;
    std::vector<uint8_t> raw(bytes);
    if (!CryptStringToBinaryA(cipher.c_str(), 0, CRYPT_STRING_BASE64, raw.data(), &bytes,
                              nullptr, nullptr))
        return false;
    DATA_BLOB in{ bytes, raw.data() };
    DATA_BLOB blob{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &blob))
        return false;
    out.assign(reinterpret_cast<char*>(blob.pbData), blob.cbData);
    LocalFree(blob.pbData);
    return true;
}

uint64_t Profile::totalSize() const {
    return win::dirSizeUtf8(dir_);
}

} // namespace aegis
