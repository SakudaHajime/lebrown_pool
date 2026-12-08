#include "app/App.h"

#include <windows.h>

namespace {

// 程序内所有资源、配置与日志都使用相对路径；从快捷方式启动时工作目录并不
// 保证是 exe 所在目录，所以启动时统一切到 exe 目录。
void useExecutableDirectory() {
    wchar_t buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return;
    }
    for (DWORD i = length; i > 0; --i) {
        if (buffer[i - 1] == L'\\' || buffer[i - 1] == L'/') {
            buffer[i - 1] = L'\0';
            SetCurrentDirectoryW(buffer);
            return;
        }
    }
}

}  // namespace

int main() {
    useExecutableDirectory();
    App app;
    const int code = app.run();
    if (code != 0) {
        // 程序以 GUI 子系统运行、没有控制台，初始化失败时必须用系统消息框
        // 提示用户；宽字符接口不受代码页影响，中文不会乱码。
        MessageBoxW(nullptr,
                    L"LeBrownPool 启动失败。\n\n"
                    L"详细原因已写入同目录下的 lebrownpool.log。\n"
                    L"常见原因：显卡驱动不支持 OpenGL 4.5。",
                    L"LeBrownPool", MB_OK | MB_ICONERROR);
    }
    return code;
}
