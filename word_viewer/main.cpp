// COCA 20000 Word Viewer - native Win32 desktop application.
// The word list is embedded into the EXE as an RCDATA resource.

#include <windows.h>

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "resource.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace {

struct WordEntry {
    std::wstring name;
    std::vector<std::wstring> trans;
    std::wstring ukphone;
    std::wstring usphone;
};

std::vector<WordEntry> g_words;
size_t g_index = 0;
HFONT g_fontBig = nullptr;
HFONT g_fontBody = nullptr;
HFONT g_fontButton = nullptr;

// ------------------------------------------------------------------ UTF-8 --

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                        &out[0], n);
    return out;
}

void appendUtf8(std::string& out, unsigned cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// --------------------------------------------------------- JSON parsing ----

// Small streaming parser tailored to the shape of coca20000.json:
// an array of objects, each containing four fields. Unknown fields are
// skipped safely, string escapes (including \uXXXX) are decoded.
class JsonParser {
public:
    explicit JsonParser(const std::string& json)
        : p_(json.data()), end_(json.data() + json.size()) {}

    bool parse(std::vector<WordEntry>& out) {
        skipWs();
        if (!eat('[')) return false;
        skipWs();
        if (eat(']')) return true;

        for (;;) {
            skipWs();
            WordEntry word;
            if (!parseObject(word)) return false;
            out.push_back(std::move(word));
            skipWs();
            if (eat(']')) break;
            if (!eat(',')) return false;
        }
        return true;
    }

private:
    const char* p_;
    const char* end_;

    void skipWs() {
        while (p_ < end_ && (*p_ == ' ' || *p_ == '\t' ||
                             *p_ == '\r' || *p_ == '\n')) {
            ++p_;
        }
    }

    bool eat(char c) {
        if (p_ < end_ && *p_ == c) {
            ++p_;
            return true;
        }
        return false;
    }

    bool readHex4(unsigned& value) {
        if (end_ - p_ < 4) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            unsigned char c = static_cast<unsigned char>(p_[i]);
            unsigned digit;
            if (c >= '0' && c <= '9')      digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return false;
            value = value * 16 + digit;
        }
        p_ += 4;
        return true;
    }

    bool parseString(std::wstring& out) {
        if (!eat('"')) return false;
        std::string bytes;
        while (p_ < end_ && *p_ != '"') {
            unsigned char c = static_cast<unsigned char>(*p_);
            if (c != '\\') {
                bytes.push_back(static_cast<char>(c));
                ++p_;
                continue;
            }
            ++p_;
            if (p_ >= end_) return false;
            char esc = *p_++;
            switch (esc) {
                case '"':  bytes.push_back('"');  break;
                case '\\': bytes.push_back('\\'); break;
                case '/':  bytes.push_back('/');  break;
                case 'b':  bytes.push_back('\b'); break;
                case 'f':  bytes.push_back('\f'); break;
                case 'n':  bytes.push_back('\n'); break;
                case 'r':  bytes.push_back('\r'); break;
                case 't':  bytes.push_back('\t'); break;
                case 'u': {
                    unsigned cp = 0;
                    if (!readHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF &&
                        end_ - p_ >= 6 && p_[0] == '\\' && p_[1] == 'u') {
                        const char* save = p_;
                        p_ += 2;
                        unsigned low = 0;
                        if (readHex4(low) && low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        } else {
                            p_ = save;
                        }
                    }
                    appendUtf8(bytes, cp);
                    break;
                }
                default:
                    return false;
            }
        }
        if (p_ >= end_ || !eat('"')) return false;
        out = utf8ToWide(bytes);
        return true;
    }

    bool parseStringArray(std::vector<std::wstring>& out) {
        if (!eat('[')) return false;
        skipWs();
        if (eat(']')) return true;
        for (;;) {
            skipWs();
            std::wstring value;
            if (!parseString(value)) return false;
            out.push_back(std::move(value));
            skipWs();
            if (eat(']')) break;
            if (!eat(',')) return false;
        }
        return true;
    }

    bool skipValue() {
        skipWs();
        if (p_ >= end_) return false;
        if (*p_ == '"') {
            std::wstring ignored;
            return parseString(ignored);
        }
        if (*p_ == '{' || *p_ == '[') {
            int depth = 0;
            while (p_ < end_) {
                if (*p_ == '"') {
                    std::wstring ignored;
                    if (!parseString(ignored)) return false;
                    continue;
                }
                if (*p_ == '{' || *p_ == '[') {
                    ++depth;
                } else if (*p_ == '}' || *p_ == ']') {
                    --depth;
                    if (depth == 0) {
                        ++p_;
                        return true;
                    }
                }
                ++p_;
            }
            return false;
        }
        while (p_ < end_ && *p_ != ',' && *p_ != '}' && *p_ != ']' &&
               *p_ != ' ' && *p_ != '\t' && *p_ != '\r' && *p_ != '\n') {
            ++p_;
        }
        return true;
    }

    bool parseObject(WordEntry& word) {
        if (!eat('{')) return false;
        skipWs();
        if (eat('}')) return true;
        for (;;) {
            skipWs();
            std::wstring key;
            if (!parseString(key)) return false;
            skipWs();
            if (!eat(':')) return false;
            skipWs();

            bool ok = true;
            if (key == L"trans")       ok = parseStringArray(word.trans);
            else if (key == L"name")   ok = parseString(word.name);
            else if (key == L"ukphone") ok = parseString(word.ukphone);
            else if (key == L"usphone") ok = parseString(word.usphone);
            else                       ok = skipValue();
            if (!ok) return false;

            skipWs();
            if (eat('}')) break;
            if (!eat(',')) return false;
        }
        return true;
    }
};

std::string loadJsonResource(HINSTANCE hInst) {
    HRSRC hRes = FindResourceW(hInst, MAKEINTRESOURCEW(IDR_JSON), RT_RCDATA);
    if (!hRes) throw std::runtime_error("FindResource(RCDATA) failed");
    HGLOBAL hMem = LoadResource(hInst, hRes);
    if (!hMem) throw std::runtime_error("LoadResource failed");
    const DWORD size = SizeofResource(hInst, hRes);
    const char* data = static_cast<const char*>(LockResource(hMem));
    if (!data || size == 0) throw std::runtime_error("empty JSON resource");
    return std::string(data, data + size);
}

// ---------------------------------------------------------------- UI ------

HFONT makeFont(int heightPx, bool bold) {
    return CreateFontW(-heightPx, 0, 0, 0,
                       bold ? FW_BOLD : FW_NORMAL,
                       FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET,
                       OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE,
                       L"Microsoft YaHei");
}

HWND addControl(HWND parent, const wchar_t* className, const wchar_t* text,
                DWORD style, int id, HFONT font, DWORD exStyle = 0) {
    HWND h = CreateWindowExW(exStyle, className, text, style,
                             0, 0, 0, 0, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    if (h) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return h;
}

void layout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int width = rc.right;
    const int height = rc.bottom;
    const int margin = 20;

    int y = 14;
    MoveWindow(GetDlgItem(hwnd, IDC_POS), margin, y,
               width - 2 * margin, 24, TRUE);
    y += 32;

    MoveWindow(GetDlgItem(hwnd, IDC_TITLE), margin, y,
               width - 2 * margin, 48, TRUE);
    y += 56;

    const int buttonHeight = 38;
    const int buttonWidth = 124;
    const int gap = 14;
    const int buttonY = height - buttonHeight - 18;
    int bodyHeight = buttonY - y - 12;
    if (bodyHeight < 40) bodyHeight = 40;

    MoveWindow(GetDlgItem(hwnd, IDC_BODY), margin, y,
               width - 2 * margin, bodyHeight, TRUE);

    const int totalWidth = 4 * buttonWidth + 3 * gap;
    int x = (width - totalWidth) / 2;
    if (x < margin) x = margin;
    MoveWindow(GetDlgItem(hwnd, IDC_FIRST), x, buttonY, buttonWidth, buttonHeight, TRUE); x += buttonWidth + gap;
    MoveWindow(GetDlgItem(hwnd, IDC_PREV),  x, buttonY, buttonWidth, buttonHeight, TRUE); x += buttonWidth + gap;
    MoveWindow(GetDlgItem(hwnd, IDC_NEXT),  x, buttonY, buttonWidth, buttonHeight, TRUE); x += buttonWidth + gap;
    MoveWindow(GetDlgItem(hwnd, IDC_LAST),  x, buttonY, buttonWidth, buttonHeight, TRUE);
}

void renderEntry(HWND hwnd) {
    if (g_words.empty()) return;
    const WordEntry& word = g_words[g_index];

    std::wstring title = word.name;
    if (!word.ukphone.empty()) title += L"    英 [" + word.ukphone + L"]";
    if (!word.usphone.empty()) title += L"    美 [" + word.usphone + L"]";

    std::wstring body;
    if (word.trans.empty()) {
        body = L"（暂无释义）";
    } else {
        for (size_t i = 0; i < word.trans.size(); ++i) {
            body += std::to_wstring(i + 1) + L". " + word.trans[i] + L"\r\n";
        }
    }

    std::wstring position = L"第 " + std::to_wstring(g_index + 1) +
                            L" / " + std::to_wstring(g_words.size()) +
                            L" 个单词";

    SetWindowTextW(GetDlgItem(hwnd, IDC_TITLE), title.c_str());
    SetWindowTextW(GetDlgItem(hwnd, IDC_BODY), body.c_str());
    SetWindowTextW(GetDlgItem(hwnd, IDC_POS), position.c_str());
    SetWindowTextW(hwnd, (L"COCA 20000 单词查看器 - " + word.name).c_str());

    HWND bodyCtrl = GetDlgItem(hwnd, IDC_BODY);
    SendMessageW(bodyCtrl, EM_SETSEL, 0, 0);
    SendMessageW(bodyCtrl, EM_SCROLLCARET, 0, 0);

    const bool hasPrev = g_index > 0;
    const bool hasNext = g_index + 1 < g_words.size();
    EnableWindow(GetDlgItem(hwnd, IDC_FIRST), hasPrev);
    EnableWindow(GetDlgItem(hwnd, IDC_PREV), hasPrev);
    EnableWindow(GetDlgItem(hwnd, IDC_NEXT), hasNext);
    EnableWindow(GetDlgItem(hwnd, IDC_LAST), hasNext);
}

void goTo(HWND hwnd, size_t index) {
    if (g_words.empty()) return;
    if (index >= g_words.size()) index = g_words.size() - 1;
    g_index = index;
    renderEntry(hwnd);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        addControl(hwnd, L"Static", L"", WS_CHILD | WS_VISIBLE | SS_SUNKEN,
                   IDC_POS, g_fontBody);
        addControl(hwnd, L"Static", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
                   IDC_TITLE, g_fontBig);
        addControl(hwnd, L"Edit", L"",
                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER |
                   ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
                   IDC_BODY, g_fontBody);
        addControl(hwnd, L"Button", L"第一个", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                   IDC_FIRST, g_fontButton);
        addControl(hwnd, L"Button", L"上一个", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                   IDC_PREV, g_fontButton);
        addControl(hwnd, L"Button", L"下一个", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                   IDC_NEXT, g_fontButton);
        addControl(hwnd, L"Button", L"最后一个", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                   IDC_LAST, g_fontButton);
        layout(hwnd);
        renderEntry(hwnd);
        return 0;

    case WM_SIZE:
        layout(hwnd);
        return 0;

    case WM_COMMAND:
        // Button clicks report the control ID; accelerators report the command ID.
        switch (LOWORD(wParam)) {
        case IDC_FIRST: case ID_GO_FIRST: goTo(hwnd, 0); break;
        case IDC_PREV:  case ID_GO_PREV:  goTo(hwnd, g_index > 0 ? g_index - 1 : 0); break;
        case IDC_NEXT:  case ID_GO_NEXT:  goTo(hwnd, g_index + 1); break;
        case IDC_LAST:  case ID_GO_LAST:  goTo(hwnd, g_words.size() - 1); break;
        }
        return 0;

    case WM_DESTROY:
        if (g_fontBig)    DeleteObject(g_fontBig);
        if (g_fontBody)   DeleteObject(g_fontBody);
        if (g_fontButton) DeleteObject(g_fontButton);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int cmdShow) {
    try {
        const std::string json = loadJsonResource(hInst);
        JsonParser parser(json);
        std::vector<WordEntry> words;
        words.reserve(20199);
        if (!parser.parse(words) || words.empty()) {
            throw std::runtime_error("failed to parse word list");
        }
        g_words = std::move(words);
    } catch (const std::exception& e) {
        MessageBoxA(nullptr, e.what(), "COCA Word Viewer - Error", MB_ICONERROR);
        return 1;
    }

    g_fontBig = makeFont(26, true);
    g_fontBody = makeFont(18, false);
    g_fontButton = makeFont(17, false);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = windowProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"COCAWordViewerClass";
    if (!RegisterClassExW(&wc)) {
        MessageBoxW(nullptr, L"RegisterClassEx failed", L"Error", MB_ICONERROR);
        return 1;
    }

    HWND hwnd = CreateWindowExW(0, L"COCAWordViewerClass",
                                L"COCA 20000 单词查看器",
                                WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, 980, 640,
                                nullptr, nullptr, hInst, nullptr);
    if (!hwnd) {
        MessageBoxW(nullptr, L"CreateWindowEx failed", L"Error", MB_ICONERROR);
        return 1;
    }

    HACCEL accel = LoadAcceleratorsW(hInst, MAKEINTRESOURCEW(IDR_ACCEL));
    ShowWindow(hwnd, cmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!accel || !TranslateAcceleratorW(hwnd, accel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return 0;
}
