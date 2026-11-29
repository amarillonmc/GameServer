#include "stdafx.h"
#include "ConfigStudioHost.h"
#include "resource.h"
#include <atlbase.h>
#include <metahost.h>
#include <process.h>
#include <memory>
#include <string>
#include <vector>

#pragma comment(lib, "mscoree.lib")
#pragma comment(lib, "ole32.lib")

namespace
{
    struct Context
    {
        HWND owner;
        std::wstring assembly;
        std::wstring arguments;
    };

    // Only the GS window thread accesses these values.
    bool ready = false;
    bool castleServer = false;
    bool reloading = false;
    std::wstring directory;
    std::vector<std::wstring> bindings[3];
    Context context = {};
    HANDLE editorThread = NULL;
    DWORD editorThreadId = 0;

    std::wstring CurrentDirectory()
    {
        DWORD size = GetCurrentDirectoryW(0, NULL);
        if (!size) return std::wstring();
        std::vector<wchar_t> buffer(size);
        DWORD written = GetCurrentDirectoryW(size, &buffer[0]);
        return written && written < size ? std::wstring(&buffer[0], written) : std::wstring();
    }

    std::wstring EditorAssembly()
    {
        std::vector<wchar_t> buffer(512);
        for (;;)
        {
            DWORD count = GetModuleFileNameW(NULL, &buffer[0], (DWORD)buffer.size());
            if (!count) return std::wstring();
            if (count < buffer.size())
            {
                std::wstring path(&buffer[0], count);
                size_t slash = path.find_last_of(L"\\/");
                if (slash == std::wstring::npos) return std::wstring();
                return path.substr(0, slash + 1) + L"TitanServerStudio.exe";
            }
            if (buffer.size() >= 32768) return std::wstring();
            buffer.resize(buffer.size() * 2);
        }
    }

    void AppendBindings(std::wstring& result, unsigned kind, const wchar_t* group,
                        const char (*paths)[256], size_t count)
    {
        bindings[kind].clear();
        bindings[kind].reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            wchar_t name[32], path[257] = {};
            swprintf_s(name, L"\n%ls%02u=", group, (unsigned)i);
            int length = (int)strnlen_s(paths[i], 256);
            // These are the ANSI paths passed to the native GS file readers.
            MultiByteToWideChar(CP_ACP, 0, paths[i], length, path, 256);
            bindings[kind].push_back(path);
            result.append(name).append(path);
        }
    }

    HRESULT RunEditor(const Context& ctx, DWORD& editorResult)
    {
        CComPtr<ICLRMetaHost> meta;
        CComPtr<ICLRRuntimeInfo> version;
        CComPtr<ICLRRuntimeHost> runtime;
        HRESULT hr = CLRCreateInstance(CLSID_CLRMetaHost, IID_PPV_ARGS(&meta));
        if (FAILED(hr)) return hr;
        hr = meta->GetRuntime(L"v4.0.30319", IID_PPV_ARGS(&version));
        if (FAILED(hr)) return hr;
        hr = version->GetInterface(CLSID_CLRRuntimeHost, IID_PPV_ARGS(&runtime));
        if (FAILED(hr)) return hr;
        hr = runtime->Start();
        if (FAILED(hr)) return hr;
        return runtime->ExecuteInDefaultAppDomain(ctx.assembly.c_str(),
            L"TitanServerStudio.HostedEditor", L"Run", ctx.arguments.c_str(), &editorResult);
    }

    unsigned __stdcall EditorMain(void* arg)
    {
        std::unique_ptr<Context> ctx(static_cast<Context*>(arg));
        HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        DWORD code = 0;
        HRESULT hr = SUCCEEDED(init) ? RunEditor(*ctx, code) : init;
        if (SUCCEEDED(init)) CoUninitialize();
        if (FAILED(hr) || code != 0)
        {
            wchar_t detail[192];
            swprintf_s(detail, L"Could not open the configuration editor (CLR 0x%08X, editor %u).\n\n",
                       (unsigned)hr, (unsigned)code);
            MessageBoxW(ctx->owner, (std::wstring(detail) + ctx->assembly).c_str(),
                        L"Server Configuration", MB_OK | MB_ICONERROR);
        }
        return 0;
    }

    BOOL CALLBACK ActivateEditor(HWND window, LPARAM)
    {
        if (!IsWindowVisible(window)) return TRUE;
        if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
        SetForegroundWindow(GetLastActivePopup(window));
        return FALSE;
    }

    bool IsReload(int command)
    {
        switch (command)
        {
        case IDM_CASTLE_SIEGE_RELOAD: return castleServer;
        case IDM_MONSTER_POSITION_RELOAD: case IDM_SHOP_RELOAD:
        case IDM_MAP_SERVER_INFO_RELOAD: case IDM_OPTION_RELOAD:
        case IDM_GAMEGUARD_INFO_RELOAD: case IDM_CASHSHOP_OPTION_RELOAD:
        case IDM_RELOAD_ALL_EVENT: case IDM_RELOAD_DEVILSQUARE: case IDM_RELOAD_BLOODCASTLE:
        case IDM_RELOAD_CHAOSCASTLE: case IDM_RELOAD_GOLDENTROOP_ATTACK:
        case IDM_RELOAD_WHITEMAGE_ATTACK: case IDM_RELOAD_LOVE_PANGPANG:
        case IDM_RELOAD_FIRECRACKER: case IDM_RELOAD_HEART_OF_LOVE:
        case IDM_RELOAD_CHRISTMAS_RIBBONBOX: case IDM_RELOAD_VALENTINE_DAY_CHOCOLATE_BOX:
        case IDM_RELOAD_WHITE_DAY_CANDY_BOX: case IDM_RELOAD_ALL_ETC_OPTION:
        case IDM_RELOAD_CREATE_CHARACTER: case IDM_RELOAD_GUILD: case IDM_RELOAD_TRADE:
        case IDM_RELOAD_CHAOSBOX: case IDM_RELOAD_PERSONAL_SHOP: case IDM_RELOAD_PK_ITEM_DROP:
        case IDM_RELOAD_ITEM_DROP_RATE: case IDM_RELOAD_SPEEDHACK:
        case IDM_RELOAD_GAMEGUARD_CHECKSUM_CHECK:
            return true;
        default:
            return false;
        }
    }
}

void ConfigStudioHost::Initialize(HWND window, bool castle, const char (*data)[256], size_t dataCount,
                                  const char (*shops)[256], size_t shopCount, const char (*bags)[256], size_t bagCount)
{
    directory = CurrentDirectory();
    castleServer = castle;
    context.owner = window;
    context.assembly = EditorAssembly();
    wchar_t hwndText[32];
    swprintf_s(hwndText, L"%Iu", (size_t)window);
    context.arguments = hwndText;
    context.arguments.append(castle ? L"\nCastle\n" : L"\nNormal\n").append(directory);
    AppendBindings(context.arguments, 0, L"Data", data, dataCount);
    AppendBindings(context.arguments, 1, L"Shop", shops, shopCount);
    AppendBindings(context.arguments, 2, L"EventBag", bags, bagCount);
    ready = !directory.empty() && !context.assembly.empty();
}

void ConfigStudioHost::Open(HWND window)
{
    if (!ready)
    {
        MessageBoxW(window, L"Wait until this GameServer has finished initialization.",
                    L"Server Configuration", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (editorThread && WaitForSingleObject(editorThread, 0) == WAIT_TIMEOUT)
    {
        EnumThreadWindows(editorThreadId, ActivateEditor, 0);
        return;
    }
    if (editorThread) { CloseHandle(editorThread); editorThread = NULL; }
    DWORD attr = GetFileAttributesW(context.assembly.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
    {
        MessageBoxW(window, (L"Install the configuration editor alongside this server:\n\n" +
                    context.assembly).c_str(), L"Server Configuration", MB_OK | MB_ICONWARNING);
        return;
    }
    std::unique_ptr<Context> args(new Context(context));
    unsigned id = 0;
    // Transfer ownership before the new thread can run.
    Context* worker = args.release();
    editorThread = (HANDLE)_beginthreadex(NULL, 0, EditorMain, worker, 0, &id);
    if (!editorThread)
    {
        delete worker;
        MessageBoxW(window, L"Could not start the configuration editor thread.", L"Server Configuration", MB_OK | MB_ICONERROR);
    }
    editorThreadId = id;
}

void ConfigStudioHost::Closing()
{
    ready = false;
    if (editorThread) { CloseHandle(editorThread); editorThread = NULL; }
}

bool ConfigStudioHost::HandleMessage(UINT message, WPARAM wp, LPARAM lp, bool (*dispatch)(int), LRESULT& result)
{
    static const UINT profile = RegisterWindowMessageW(L"TitanServerStudio.GameServer.Profile.v1");
    static const UINT reload = RegisterWindowMessageW(L"TitanServerStudio.GameServer.Reload.v1");
    static const UINT binding = RegisterWindowMessageW(L"TitanServerStudio.GameServer.Binding.v1");
    if (binding && message == binding)
    {
        // Only immutable startup slots. Length includes the terminator so an
        // unbound slot is distinguishable from an unsupported request.
        result = 0;
        const unsigned group = (unsigned)(wp >> 8), index = (unsigned)(wp & 255);
        if (ready && group < 3 && index < bindings[group].size()) {
            const std::wstring& value = bindings[group][index];
            if (lp == -1) result = (LRESULT)value.size() + 1;
            else if (lp >= 0 && (size_t)lp < value.size()) result = value[(size_t)lp];
        }
        return true;
    }
    static const UINT gate = RegisterWindowMessageW(L"TitanServerStudio.GameServer.EventGate.v1");
    if (gate && message == gate)
    {
        result = ready && !reloading && !lp && wp >= RaklionMonsters && wp <= SwampMonsters ?
            ReadEventGate((unsigned)wp) : 0;
        return true;
    }
    if (profile && message == profile)
    {
        result = 0;
        switch (wp)
        {
        case 0: if (ready) result = castleServer ? 2 : 1; break;
        case 1: result = directory.size(); break;
        case 2: if (lp >= 0 && (size_t)lp < directory.size()) result = directory[(size_t)lp]; break;
        case 3: result = ready ? 1 : 0; break;
        }
        return true;
    }
    if (!reload || message != reload) return false;
    result = 0;
    if (ready && !reloading && lp == 0 && wp <= 0xffff && IsReload((int)wp))
    {
        reloading = true;
        result = dispatch((int)wp) ? 1 : 0;
        reloading = false;
    }
    return true;
}
