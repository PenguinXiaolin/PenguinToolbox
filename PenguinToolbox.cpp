/* =====================================================================
 *  企鹅工具箱（Penguin Toolbox）
 *  一个用 C++ 写的 Windows 控制台小工具箱
 * ---------------------------------------------------------------------
 *  运行平台：Windows（部分功能需要管理员权限）
 *  系统依赖：kernel32 / user32 / shell32 / advapi32，均为系统自带
 *
 *  功能一览：
 *    1. 系统工具箱：系统信息、版本号、CPU/内存/显卡/BIOS 查询、
 *       进程与驱动列表、dxdiag、chkdsk 修复、sfc 扫描、网络测试；
 *    2. 日常工具箱：常用网站快捷入口（均为第三方站点）；
 *    3. 幸运值查询：每日运势签文，抽到 100 有彩蛋奖励；
 *    4. 更换主题：控制台配色方案；
 *    5. 企鹅小铺：用幸运值购买零食与永久收藏，还可与我交谈；
 *    6. 重置存档：清空进度，回到「首次启动」的状态；
 *    7. 关于作者。
 *
 *  存档位置：%APPDATA%\企鹅工具箱\profile.txt
 *  	单行损坏只会被跳过，不会让程序崩溃，因为我早会料到你们会乱搞存档。
 *
 * ===================================================================== */
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <utility>
#include <vector>
#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#endif
using namespace std;

namespace {

/* =====================================================================
 *  一、全局状态与常量
 * ===================================================================== */

constexpr int kInitLucky   = 50;   // 新玩家初始幸运值（首次运行时写入存档）
constexpr int kSignMin     = 15;   // 每日签到的幸运值下限
constexpr int kSignMax     = 30;   // 每日签到的幸运值上限
constexpr int kPerfectGift = 50;   // 运势抽到 100 时的彩蛋奖励
constexpr int kFishRefund  = 25;   // 投喂鱼时企鹅回赠的幸运值
constexpr int kFishChance  = 30;   // 回赠概率（用的百分比）

bool g_elevated    = false;   // 当前进程是否以管理员身份运行
bool g_signedToday = false;   // 本次启动是否刚刚完成签到（true 时菜单显示「+N」）
int  g_signBonus   = 0;       // 本次签到实际获得的幸运值，仅用于显示

/* ---------------------------------------------------------------------
 *  二、随机数
 * ------------------------------------------------------------------- */

mt19937& rng() {
    static mt19937 engine{ random_device{}() };
    return engine;
}

int randInt(int low, int high) {
    if (low > high) swap(low, high);
    return uniform_int_distribution<int>(low, high)(rng());
}

/* ---------------------------------------------------------------------
 *  三、控制台：清屏、主题配色
 * ------------------------------------------------------------------- */

HANDLE consoleOut() {
    return GetStdHandle(STD_OUTPUT_HANDLE);
}

struct Theme {
    const char* name;
    WORD        attr;
};

const Theme kThemes[] = {
    { "默认主题", FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE },   // 黑底浅灰字
    { "黑客终端", FOREGROUND_GREEN | FOREGROUND_INTENSITY },               // 黑底亮绿字
    { "纸质文件", BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE },   // 白底黑字
    { "安装界面", BACKGROUND_BLUE | FOREGROUND_INTENSITY |
                  FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE },   // 蓝底白字
    { "醒目提示", BACKGROUND_GREEN | FOREGROUND_RED | FOREGROUND_GREEN |
                  FOREGROUND_INTENSITY },                                  // 绿底亮黄字
};
constexpr int kThemeCount = static_cast<int>(sizeof(kThemes) / sizeof(kThemes[0]));

WORD g_baseAttr = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;

void setConsoleEncoding() {
    SetConsoleOutputCP(GetACP());
    SetConsoleCP(GetACP());
}

void clearScreen() {
    HANDLE handle = consoleOut();
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(handle, &info)) {
        system("cls");
        return;
    }
    const DWORD cells = static_cast<DWORD>(info.dwSize.X) * info.dwSize.Y;
    const COORD home = { 0, 0 };
    DWORD written = 0;
    FillConsoleOutputCharacterA(handle, ' ', cells, home, &written);
    FillConsoleOutputAttribute(handle, g_baseAttr, cells, home, &written);
    SetConsoleCursorPosition(handle, home);
    SetConsoleTextAttribute(handle, g_baseAttr);
}

void applyTheme(int index) {
    if (index < 0 || index >= kThemeCount) index = 0;
    g_baseAttr = kThemes[index].attr;
    clearScreen();
}

void printRule(int width = 37, char ch = '=') {
    cout << string(static_cast<size_t>(width), ch) << "\n";
}

void printSection(const char* title) {
    cout << "========== " << title << " ==========\n";
}

/* ---------------------------------------------------------------------
 *  四、Win32 小工具：字符转换、用户名、起进程、权限
 * ------------------------------------------------------------------- */

string narrowFromWide(const wstring& text) {
    if (text.empty()) return string();
    const int need = WideCharToMultiByte(CP_ACP, 0, text.data(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (need <= 0) return string();
    string out(static_cast<size_t>(need), '\0');
    WideCharToMultiByte(CP_ACP, 0, text.data(), static_cast<int>(text.size()),
                        &out[0], need, nullptr, nullptr);
    return out;
}

wstring wideFromNarrow(const string& text) {
    if (text.empty()) return wstring();
    const int need = MultiByteToWideChar(CP_ACP, 0, text.data(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0);
    if (need <= 0) return wstring();
    wstring out(static_cast<size_t>(need), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()),
                        &out[0], need);
    return out;
}

string windowsUserName() {
    wchar_t buffer[256] = { 0 };
    DWORD length = 256;
    if (!GetUserNameW(buffer, &length)) return "我的企鹅";
    string name = narrowFromWide(buffer);
    return name.empty() ? string("我的企鹅") : name;
}

bool checkElevated() {
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    PSID adminGroup = nullptr;
    if (!AllocateAndInitializeSid(&authority, 2,
                                  SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, &adminGroup)) {
        return false;
    }
    BOOL isMember = FALSE;
    const BOOL ok = CheckTokenMembership(nullptr, adminGroup, &isMember);
    FreeSid(adminGroup);
    return ok != 0 && isMember != FALSE;
}

bool shellOpen(const wchar_t* target) {
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", target,
                                           nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

void runWideCommand(const wstring& commandLine) {
    cout.flush();
    vector<wchar_t> buffer(commandLine.begin(), commandLine.end());
    buffer.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};

    if (!CreateProcessW(nullptr, buffer.data(), nullptr, nullptr, TRUE, 0,
                        nullptr, nullptr, &startup, &process)) {
        cout << "[提示] 无法启动子进程，错误码：" << GetLastError() << "\n";
        return;
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (code != 0) cout << "[提示] 命令退出码：" << code << "\n";
}

void runPowerShell(const wchar_t* script) {
    runWideCommand(wstring(L"powershell -NoProfile -ExecutionPolicy Bypass -Command \"")
                   + script + L"\"");
}

void runCommand(const string& command) {
    cout.flush();
    const int code = system(command.c_str());
    setConsoleEncoding();
    if (code != 0) {
        cout << "\n[提示] 命令退出码：" << code
             << "（命令不存在或权限不足时会出现这种情况）\n";
    }
}

bool hasWmic() {
    static int cached = -1;
    if (cached < 0) {
        wchar_t path[MAX_PATH] = { 0 };
        cached = (SearchPathW(nullptr, L"wmic", L".exe", MAX_PATH,
                              path, nullptr) > 0) ? 1 : 0;
    }
    return cached == 1;
}

void queryWithWmic(const char* label, const char* wmicCommand,
                   const wchar_t* powerShellScript) {
    cout << "\n[" << label << "]\n";
    if (hasWmic()) {
        runCommand(wmicCommand);
    } else {
        cout << "提示：本系统没有 wmic，改用 PowerShell（CIM）查询。\n\n";
        runPowerShell(powerShellScript);
    }
}

/* ---------------------------------------------------------------------
 *  五、输入：统一走 getline，避免「要按两次回车」和残留换行
 * ------------------------------------------------------------------- */

bool g_inputClosed = false;

bool readLine(string& line) {
    if (!getline(cin, line)) {
        g_inputClosed = true;
        line.clear();
        return false;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return true;
}

void trim(string& text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && static_cast<unsigned char>(text[begin]) <= ' ') ++begin;
    while (end > begin && static_cast<unsigned char>(text[end - 1]) <= ' ') --end;
    text = text.substr(begin, end - begin);
}

int readInt(const char* prompt) {
    string line;
    for (;;) {
        if (g_inputClosed) return 0;
        cout << prompt << flush;
        if (!readLine(line)) {
            cout << "\n";
            return 0;
        }
        trim(line);
        if (line.empty()) {
            cout << "输入不能为空，请输入一个数字。\n";
            continue;
        }
        try {
            size_t used = 0;
            const long value = stol(line, &used);
            if (used == line.size() && value >= INT_MIN && value <= INT_MAX) {
                return static_cast<int>(value);
            }
        } catch (...) {
        }
        cout << "输入无效，请输入一个整数。\n";
    }
}

void pauseScreen(const char* hint = "按回车键继续...") {
    if (g_inputClosed) return;
    cout << "\n" << hint << flush;
    string ignored;
    readLine(ignored);
}

bool askYesNo(const char* prompt) {
    cout << prompt << " (y/N): " << flush;
    string line;
    if (!readLine(line)) return false;
    trim(line);
    return !line.empty() && (line[0] == 'y' || line[0] == 'Y');
}

/* ---------------------------------------------------------------------
 *  六、玩家存档：幸运值 / 头衔 / 主题 / 投喂次数 / 签到日期
 * ------------------------------------------------------------------- */

constexpr int kTitleNone    = 0;   // 无头衔
constexpr int kTitleSticker = 1;   // 企鹅贴纸
constexpr int kTitleDoll    = 2;   // 企鹅玩偶
constexpr int kTitleAxe     = 3;   // 勇气之斧
constexpr int kTitleAmber   = 4;   // 琥珀卡片
constexpr int kTitleScarf   = 5;   // 精致围巾
constexpr int kTitleBoat    = 6;   // 万重山船票
constexpr int kTitleCrown   = 7;   // 传说·企鹅王冠

const char* kTitles[] = {
    "无",               // 0 未拥有任何收藏
    "贴纸收藏家",       // 1 企鹅贴纸
    "玩偶收藏家",       // 2 企鹅玩偶
    "紫色茄子",       // 3 勇气之斧
    "我的客人",   // 4 琥珀卡片
    "黑暗王子",         // 5 精致围巾
    "轻舟客",           // 6 万重山船票
    "企鹅之王",         // 7 传说·企鹅王冠
};

constexpr int kTitleCount = static_cast<int>(sizeof(kTitles) / sizeof(kTitles[0]));

const char* titleName(int id) {
    if (id < 0 || id >= kTitleCount) return kTitles[0];
    return kTitles[id];
}

// 玩家存档：一行一个字段，保存在 %APPDATA%\企鹅工具箱\profile.txt，不然没用（恼）
struct Profile {
    long long lucky    = kInitLucky;  // 幸运值余额（本作唯一的货币）
    int       title    = 0;           // 当前展示的头衔编号
    unsigned  owned    = 0;           // 永久收藏位掩码：第 n 位 = 头衔 n 已解锁
    int       fed      = 0;           // 累计投喂鱼的次数（企鹅好感度）
    int       theme    = 0;           // 当前主题下标（对应 kThemes）
    string    lastSign;               // 最近一次签到日期 YYYY-MM-DD，用于「一天一次」
    bool      fresh    = true;        // 是否还没有存档（首次运行）；不写进文件
};

string profileFile() {
    static string cached;
    if (!cached.empty()) return cached;

    wchar_t buffer[MAX_PATH] = { 0 };
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", buffer, MAX_PATH);
    wstring dir;
    if (length > 0 && length < MAX_PATH) {
        dir.assign(buffer, length);
    } else {
        dir = L".";
    }
    dir += wideFromNarrow("\\企鹅工具箱");
    CreateDirectoryW(dir.c_str(), nullptr);
    cached = narrowFromWide(dir + L"\\profile.txt");
    return cached;
}

Profile loadProfile() {
    Profile profile;
    ifstream in(profileFile().c_str());
    if (!in) return profile;           // 没有存档：视为新玩家

    profile.fresh = false;             // 文件能打开就算有存档
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t pos = line.find('=');
        if (pos == string::npos) continue;         // 没有等号的行直接跳过
        const string key = line.substr(0, pos);
        const string value = line.substr(pos + 1);
        try {
            if (key == "lucky")      profile.lucky = stoll(value);
            else if (key == "title") profile.title = stoi(value);
            else if (key == "owned") profile.owned = static_cast<unsigned>(stoul(value));
            else if (key == "fed")   profile.fed = stoi(value);
            else if (key == "theme") profile.theme = stoi(value);
            else if (key == "sign")  profile.lastSign = value;
        } catch (...) {
            // 单行损坏就跳过，不让存档把程序搞崩
        }
    }

    if (profile.lucky < 0) profile.lucky = 0;
    if (profile.title < 0 || profile.title >= kTitleCount) profile.title = 0;
    if (profile.fed < 0) profile.fed = 0;
    if (profile.theme < 0 || profile.theme >= kThemeCount) profile.theme = 0;
    return profile;
}

bool saveProfile(const Profile& profile) {
    ofstream out(profileFile().c_str(), ios::trunc);
    if (!out) return false;
    out << "lucky=" << profile.lucky << "\n"
        << "title=" << profile.title << "\n"
        << "owned=" << profile.owned << "\n"
        << "fed="   << profile.fed   << "\n"
        << "theme=" << profile.theme << "\n"
        << "sign="  << profile.lastSign << "\n";
    return static_cast<bool>(out);
}

string todayString() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d",
             static_cast<int>(now.wYear),
             static_cast<int>(now.wMonth),
             static_cast<int>(now.wDay));
    return string(buffer);
}

bool doDailySign(Profile& profile) {
    const string today = todayString();
    if (profile.lastSign == today) return false;

    g_signBonus = randInt(kSignMin, kSignMax);
    profile.lucky += g_signBonus;
    profile.lastSign = today;
    saveProfile(profile);
    return true;
}

bool resetProfile(Profile& profile) {
    clearScreen();
    printSection("重置存档");
    cout << "存档位置：" << profileFile() << "\n\n";
    cout << "将清除：幸运值、头衔、永久收藏、投喂次数、主题、签到日期。\n";
    cout << "重置后回到首次启动的状态（幸运值 " << kInitLucky << "），此操作不可撤销。\n";
    cout << "（旧存档的头衔会自动按新编号显示，不需要为此重置。）\n\n";

    if (!askYesNo("确定要重置存档吗？")) {
        cout << "已取消，存档保持原样。\n";
        pauseScreen();
        return false;
    }
    if (!askYesNo("再确认一次：真的要忘记这一切吗？")) {
        cout << "已取消，存档保持原样。\n";
        pauseScreen();
        return false;
    }

    DeleteFileW(wideFromNarrow(profileFile()).c_str());

    Profile fresh;
    fresh.lastSign = todayString();
    profile = fresh;

    g_signedToday = false;
    g_signBonus = 0;
    applyTheme(profile.theme);

    if (!saveProfile(profile)) {
        cout << "\n[提示] 存档写入失败，请检查该目录的写入权限。\n";
        pauseScreen();
        return false;
    }

    cout << "\n已重置。你回到了最初的模样，幸运值 " << profile.lucky << "。\n";
    cout << "作者：“忘却之术已成。往昔之过，就当无事发生罢。”\n";
    pauseScreen();
    return true;
}

/* ---------------------------------------------------------------------
 *  七、我的商店（用幸运值当货币）
 * ------------------------------------------------------------------- */

struct ShopItem {
    const char* name;      // 商品名，显示在菜单里
    int         price;     // 售价（幸运值）
    bool        unique;    // true = 永久收藏：解锁头衔、只收一次钱（之后可反复切换展示）
    int         titleId;   // 买下后授予的头衔编号，0 表示不授予头衔
    bool        feed;      // true = 食物：会触发「投喂大企鹅」彩蛋（计好感度、可能回赠幸运值）
    const char* desc;      // 货架上的说明文字
    const char* flavor;    // 真正买下时打印的气氛文字（不参与任何数值计算）
};

const ShopItem kShopItems[] = {

    { "鱼", 10, false, 0, true,
      "大企鹅最爱的零食，可以反复投喂，偶尔会有惊喜。",
      "你撕开包装，大企鹅立刻凑了过来。" },

    { "热可可", 24, false, 0, false,
      "大企鹅亲手煮的热可可（它没有手，所以很可疑）。"
      "可重复购买，只换一段文字，不改变任何数值。",
      "杯子烫手，甜得发腻。作者说：“汝之口味，吾不敢恭维。”" },

    { "谜题残页", 32, false, 0, false,
      "作者写废的谜题草稿，字迹比谜面更难猜。"
      "可重复购买，只换一段文字，不改变任何数值。",
      "纸页上只写了一行：“何物越洗越脏？”背面的答案被人用墨涂掉了。" },
      
    { "企鹅贴纸", 36, true, kTitleSticker, false,
      "印着企鹅的贴纸，一次性收藏，解锁头衔「贴纸收藏家」。",
      "你把贴纸贴在显示器边上，大企鹅好像冲你眨了下眼。" },

    { "空鸟笼", 52, false, 0, false,
      "作者的私人爱好，一只做工精细的空鸟笼。"
      "可重复购买，只换一段文字，不改变任何数值。",
      "作者把笼门打开又关上：“笼子之美，正在于它空着的时候。汝可懂？”" },

    { "企鹅玩偶", 66, true, kTitleDoll, false,
      "抱起来软软的，一次性收藏，解锁头衔「玩偶收藏家」。",
      "你把玩偶摆在桌角，房间一下子热闹起来。" },

    { "勇气之斧", 128, true, kTitleAxe, false,
      "来自一个怪物的闪光斧头，英雄专用，解锁头衔「紫色茄子」。",
      "斧刃映着灯，晃得人眼花。" },

    { "琥珀卡片", 188, true, kTitleAmber, false,
      "一块黏在你身上的正方形护符，其实就是标签贴，一次性收藏，解锁头衔「作者的客人」。",
      "标签贴微微发烫，作者冲你点了点头：“汝目光甚佳。”" },

    { "精致围巾", 188, true, kTitleScarf, false,
      "能提升治疗效果的精致围巾，但没有攻击力，一次性收藏，"
      "解锁头衔「黑暗王子」。",
      "围巾上还留着别人的体温。" },

    { "万重山船票", 288, true, kTitleBoat, false,
      "单程票，目的地未知，一次性收藏，解锁头衔「轻舟客」。",
      "你把船票收好，忽然想起那句“轻舟已过万重山”。" },

    { "传说·企鹅王冠", 888, true, kTitleCrown, false,
      "企鹅之王的象征，镇店之宝，一次性收藏，解锁头衔「企鹅之王」。",
      "王冠落下的瞬间，整间小铺都安静了。" },
};

constexpr int kShopItemCount =
    static_cast<int>(sizeof(kShopItems) / sizeof(kShopItems[0]));

constexpr int kShopTalkChoice = kShopItemCount + 1;

void showShopMenu(const Profile& profile) {
    clearScreen();
    printSection("作者的商店");
    cout << "“欢迎，欢迎，我那些勇敢的英雄们！”\n";
    cout << "“汝等需购何物？”\n";
    cout << "                              —— 作者\n\n";
    cout << "你的幸运值：" << profile.lucky
         << "    当前头衔：" << titleName(profile.title) << "\n";
    printRule(37, '-');
    for (int i = 0; i < kShopItemCount; ++i) {
        const ShopItem& item = kShopItems[i];
        cout << " " << (i + 1) << ". " << item.name
             << "  —— " << item.price << " 幸运值";
        cout << (item.unique ? "  [永久收藏]" : "  [可重复购买]");
        if (item.unique && item.titleId > 0 &&
            (profile.owned & (1u << item.titleId)) != 0) {
            cout << "  已拥有";
        }
        cout << "\n    " << item.desc << "\n";
    }

    cout << " " << kShopTalkChoice << ". 与作者交谈\n";
    cout << " 0. 离开小铺\n";
    printRule();
    if (profile.fed > 0) {
        cout << "（你已经投喂过企鹅 " << profile.fed << " 次）\n";
    }
}

struct TalkTopic {
    const char* name;
    const char* text;
};

const TalkTopic kTalkTopics[] = {
    { "关于你自己",
      "吾乃企鹅教主，潾尔斯特。\n"
      "吾之爱好乃...一堆。\n" },

    { "为什么卖东西给我",
      "哈哈。\n" 
      "吾不知道。\n" 
	  "吾只知道汝会来。\n" },

    { "企鹅",
      "残忍，可怖之暴君也！\n"
      "然而，王还是那英明，其将众人皆革职查办，或打入大牢。\n"
      "吾王何其仁爱！\n" },

    { "这些收藏的来历",
      "贴纸、玩偶、王冠，皆是吾亲手挑的。\n"
      "其它啊。世上难得。\n"
      "至于船票，单程，不设退路。切记：轻舟已过万重山。\n" },

    { "关于幸运值",
      "幸运值者，英雄之胆气也，亦是吾铺中之银钱。\n"
      "每日签一次到，吾便添汝几分盘缠；运势满百之时，"
      "那只大企鹅会吐出一份贺礼——它胃口甚好。\n"
      "切记：莫把运气当本事，也莫把本事当运气。\n" },

    { "忘却之术（重置存档）",
      "汝欲从头再来？吾倒有一术，唤作「忘却」。\n"
      "此法一施，头衔、收藏、投喂之事，皆归虚无，幸运值亦回到最初之数。\n"
      "主菜单「重置存档」即是。慎用，吾不负责寻回记忆。\n"
      "当然，往昔之过本就无事发生，忘与不忘，差别不大。\n" },
};

constexpr int kTalkTopicCount =
    static_cast<int>(sizeof(kTalkTopics) / sizeof(kTalkTopics[0]));

void shopTalk(const Profile& profile) {
    int choice = -1;
    while (!g_inputClosed && choice != 0) {
        clearScreen();
        printSection("与作者的交谈");
        cout << "“啊，汝欲了解何事？”\n\n";
        for (int i = 0; i < kTalkTopicCount; ++i) {
            cout << " " << (i + 1) << ". " << kTalkTopics[i].name << "\n";
        }
        cout << " 0. 告辞\n";
        printRule(32);
        choice = readInt("请输入选项: ");

        if (choice == 0) break;
        if (choice < 1 || choice > kTalkTopicCount) {
            cout << "\n无效选项，请重新输入。\n";
            pauseScreen();
            continue;
        }
        const int index = choice - 1;
        cout << "\n";
        printRule(37, '-');
        cout << kTalkTopics[index].text;
        if (index == 4) {
            cout << "（汝如今囊中有 " << profile.lucky << " 点幸运值。）\n";
        }
        if (index == 2 && (profile.owned & (1u << kTitleCrown)) != 0) {
            cout << "（作者瞥了眼汝头上的王冠，笑意深了几分。）\n";
        }
        printRule(37, '-');
        pauseScreen("按回车键继续交谈...");
    }
    if (!g_inputClosed) cout << "\n作者：“慢走。谜题常在，铺子常开。”\n";
}

void buyItem(Profile& profile, const ShopItem& item) {
    cout << "\n[购买] " << item.name << "\n";

    if (item.unique && item.titleId > 0 &&
        (profile.owned & (1u << item.titleId)) != 0) {
        if (profile.title == item.titleId) {
            cout << "这件收藏正展示在你身上，头衔已经是「"
                 << titleName(profile.title) << "」。\n";
            return;
        }
        profile.title = item.titleId;
        saveProfile(profile);
        cout << "你重新取出这件收藏。头衔变更为「"
             << titleName(profile.title) << "」。\n";
        return;
    }

    if (profile.lucky < item.price) {
        cout << "作者：汝盘缠紧缺。\n";
        cout << "幸运值不足：还差 " << (item.price - profile.lucky) << " 点。\n";
        cout << "提示：每天启动本程序可签到领取幸运值；"
                "在“幸运值查询”里抽到运势 100 还有彩蛋。\n";
        return;
    }

    profile.lucky -= item.price;
    cout << "作者：谢谢！\n";
    cout << "你支付了 " << item.price << " 点幸运值。\n";
    cout << item.flavor << "\n";

    if (item.unique && item.titleId > 0) {
        profile.owned |= (1u << item.titleId);
        profile.title = item.titleId;
        cout << "获得永久收藏，头衔更新为「" << titleName(profile.title) << "」。\n";
    }

    if (item.feed) {
        ++profile.fed;
        cout << "（企鹅好感度：" << profile.fed << "）\n";
        if (randInt(1, 100) <= kFishChance) {
            profile.lucky += kFishRefund;
            cout << "企鹅打了个嗝，好像吐出什么东西：+"
                 << kFishRefund << " 幸运值！\n";
        } else {
            cout << "看着企鹅把鱼吞下去，你充满了决心。\n";
        }
    }

    if (!saveProfile(profile)) {
        cout << "（存档写入失败，本次进度可能在重启后丢失。）\n";
    }
    cout << "当前幸运值：" << profile.lucky << "\n";
}

void openShop(Profile& profile) {
    int choice = -1;
    while (!g_inputClosed && choice != 0) {
        showShopMenu(profile);
        choice = readInt("请输入要购买的编号（0 返回）: ");
        if (choice == 0) break;
        if (choice == kShopTalkChoice) {
            shopTalk(profile);
            continue;
        }
        if (choice < 1 || choice > kShopItemCount) {
            cout << "\n无效选项，请重新输入。\n";
            pauseScreen();
            continue;
        }
        buyItem(profile, kShopItems[choice - 1]);
        pauseScreen();
    }
}

/* ---------------------------------------------------------------------
 *  八、幸运值查询
 * ------------------------------------------------------------------- */
const char* fortunePoem(int fortune) {
    if (fortune <= 10) return "一万年太久，只争朝夕。";
    if (fortune <= 20) return "昔日雪如花，今来花胜雪。";
    if (fortune <= 30) return "死犹未肯输心尽，贫亦其能奈我何。";
    if (fortune <= 40) return "相思一夜情多少，地角天涯未是长。";
    if (fortune <= 50) return "海内存知己，天涯若比邻。";
    if (fortune <= 60) return "十年如未死，卷土定重来。";
    if (fortune <= 70) return "莫在意他人的目光，汝独一无二。";
    if (fortune <= 80) return "宁可枝头抱香死，何曾吹落北风中。";
    if (fortune <= 90) return "一失足成千古恨，再回头已百年身。";
    if (fortune <= 99) return "孤舟蓑笠翁，独钓寒江雪。";
    return "轻舟已过万重山。";     // 100：唯一的彩蛋档，祝君好运
}

// 运势查询页：随机 1~100 抽一次，1~99 只给签文，100 额外奖励 kPerfectGift 点幸运值
// 注意：运势本身不扣幸运值，余额只在抽到 100 时增加，还真是。？
void queryLucky(Profile& profile) {
    clearScreen();
    printSection("幸运值查询");

    const int fortune = randInt(1, 100);
    cout << "今日运势：" << fortune << " / 100\n\n";
    cout << "  " << fortunePoem(fortune) << "\n\n";

    if (fortune == 100) {
        profile.lucky += kPerfectGift;
        saveProfile(profile);
        cout << "你看这只巨型企鹅，吞了你……等等，它去哪了。\n";
        cout << "它留下 " << kPerfectGift
             << " 点幸运值作为贺礼。\n";
    } else {
        // 差的那几点只是文字玩笑，不写存档，不然会被骂死
        cout << "你看这只巨型企鹅，它吞了你今天差的那 "
             << (100 - fortune) << " 点运气。\n";
        cout << "（运势只是今天的彩头，不会扣你的幸运值。）\n";
    }

    cout << "\n";
    printRule();
    cout << "幸运值余额：" << profile.lucky << "\n";
    cout << "当前头衔：" << titleName(profile.title) << "\n";
    if (g_signedToday) cout << "今日签到：+" << g_signBonus << " 幸运值\n";
    else               cout << "今日签到：已完成\n";
    cout << "幸运值可以到主菜单的“企鹅小铺”里消费。\n";
    pauseScreen();
}

/* ---------------------------------------------------------------------
 *  九、更换主题
 * ------------------------------------------------------------------- */

void themeMenu(Profile& profile) {
    int choice = -1;
    while (!g_inputClosed && choice != 0) {
        clearScreen();
        printSection("更换主题");
        for (int i = 0; i < kThemeCount; ++i) {
            cout << " " << (i + 1) << ". " << kThemes[i].name;
            if (i == profile.theme) cout << "  (当前)";
            cout << "\n";
        }
        cout << " 0. 返回主菜单\n";
        printRule();
        choice = readInt("请输入选项: ");

        if (choice == 0) break;
        if (choice < 1 || choice > kThemeCount) {
            cout << "\n无效选项，请重新输入。\n";
            pauseScreen();
            continue;
        }
        profile.theme = choice - 1;
        applyTheme(profile.theme);
        saveProfile(profile);
        cout << "已切换到「" << kThemes[profile.theme].name << "」。\n";
        pauseScreen("按回车键返回主题菜单...");
    }
}

/* ---------------------------------------------------------------------
 *  十、系统工具箱
 * ------------------------------------------------------------------- */

void checkDisk(const char* label, const char* command) {
    if (!g_elevated) {
        cout << "\n" << label << "\n";
        cout << "此功能需要管理员权限，请关闭程序后右键“以管理员身份运行”。\n";
        pauseScreen();
        return;
    }
    cout << "\n" << label << "\n";
    cout << "即将执行：" << command << "\n";
    // 只有 chkdsk 才需要提醒「重启后生效」这件事
    if (string(command).find("chkdsk") != string::npos) {
        cout << "注意：系统盘通常会提示“是否在下次启动时检查”，"
                "输入 Y 后重启生效。\n";
    }
    if (!askYesNo("确认继续吗？")) {
        cout << "已取消。\n";
        pauseScreen();
        return;
    }
    runCommand(command);
    pauseScreen();
}

void systemToolbox() {
    int choice = -1;
    while (!g_inputClosed && choice != 0) {
        clearScreen();
        printSection("系统工具箱");
        cout << " 1. 查看系统信息\n";                 // systeminfo，输出较长
        cout << " 2. 查看系统版本号\n";               // ver
        cout << " 3. 查看 CPU 型号\n";                // wmic cpu / CIM Win32_Processor
        cout << " 4. 查看物理内存总量\n";             // wmic memorychip / CIM ComputerSystem
        cout << " 5. 查看显卡型号\n";                 // wmic path win32_videocontroller
        cout << " 6. 查看 BIOS 版本\n";               // wmic bios
        cout << " 7. 列出所有正在运行的进程\n";       // tasklist
        cout << " 8. 查看 DirectX 配置（会打开 dxdiag 窗口）\n";   // ShellExecute dxdiag.exe
        cout << " 9. 查看已安装的设备驱动列表\n";     // driverquery
        cout << "10. 检查并修复磁盘错误 (chkdsk /f)\n";            // 需管理员
        cout << "11. 检查并修复磁盘坏道 (chkdsk /r)\n";            // 需管理员，耗时很长
        cout << "12. 测试网络连通性\n";               // ping -n 4 www.baidu.com
        cout << "13. 系统文件修复 (sfc /scannow)\n";  // 需管理员，耗时较长
        cout << " 0. 返回主菜单\n";
        printRule(32);
        cout << (g_elevated ? "当前权限：管理员\n" : "当前权限：普通用户\n");
        choice = readInt("请输入选项: ");

        switch (choice) {
            case 1:
                // 汇总信息：OS 版本、启动时间、内存、补丁等，输出较多
                cout << "\n[查看系统信息] 信息较多，请稍候...\n";
                runCommand("systeminfo");
                pauseScreen();
                break;
            case 2:
                // cmd 内建命令，system() 会经由 cmd.exe 执行
                cout << "\n[查看系统版本号]\n";
                runCommand("ver");
                pauseScreen();
                break;
            case 3:
                // CPU 名称；无 wmic 时用 PowerShell 读 CIM 属性
                queryWithWmic("查看 CPU 型号", "wmic cpu get name",
                              L"Get-CimInstance Win32_Processor | "
                              L"Select-Object -ExpandProperty Name");
                pauseScreen();
                break;
            case 4:
                // 物理内存：wmic 给的是每条内存条的字节数，PowerShell 给的是换算后的 GB 总量
                queryWithWmic("查看物理内存总量", "wmic memorychip get capacity",
                              L"Get-CimInstance Win32_ComputerSystem | Format-List "
                              L"@{Name='TotalPhysicalMemory(GB)';Expression="
                              L"{[math]::Round($_.TotalPhysicalMemory/1GB,2)}}");
                pauseScreen();
                break;
            case 5:
                // 显卡名称，多显卡时会有多行
                queryWithWmic("查看显卡型号",
                              "wmic path win32_videocontroller get name",
                              L"Get-CimInstance Win32_VideoController | "
                              L"Select-Object -ExpandProperty Name");
                pauseScreen();
                break;
            case 6:
                // BIOS 版本号（SMBIOSBIOSVersion）
                queryWithWmic("查看 BIOS 版本",
                              "wmic bios get smbiosbiosversion",
                              L"Get-CimInstance Win32_BIOS | "
                              L"Select-Object -ExpandProperty SMBIOSBIOSVersion");
                pauseScreen();
                break;
            case 7:
                // 进程列表：名称、PID、内存占用，输出可能很长
                cout << "\n[正在运行的进程]\n";
                runCommand("tasklist");
                pauseScreen();
                break;
            case 8:
                // 图形/声音/输入设备信息，dxdiag 是独立窗口，随后由用户自行关闭
                cout << "\n[查看 DirectX 配置]\n";
                if (!shellOpen(L"dxdiag.exe")) {
                    cout << "无法启动 dxdiag，请确认系统组件完整。\n";
                } else {
                    cout << "已打开 DirectX 诊断工具，请在弹出的窗口中查看。\n";
                }
                pauseScreen();
                break;
            case 9:
                // 已加载的内核驱动列表
                cout << "\n[已安装的设备驱动列表]\n";
                runCommand("driverquery");
                pauseScreen();
                break;
            case 10:
                // 修复文件系统错误；系统盘需要重启后才能执行
                checkDisk("[检查并修复磁盘错误]", "chkdsk C: /f");
                break;
            case 11:
                // 扫描并尝试恢复坏扇区，速度最慢，可能长达数小时
                checkDisk("[检查并修复磁盘坏道]", "chkdsk C: /r");
                break;
            case 12:
                // 简单连通性测试：4 个 ICMP 包，域名解析也一并被验证
                cout << "\n[测试网络连通性]\n";
                cout << "正在 ping www.baidu.com（4 次）...\n\n";
                runCommand("ping -n 4 www.baidu.com");
                pauseScreen();
                break;
            case 13:
                // 系统文件完整性扫描；chkdsk 提示不会被触发
                checkDisk("[系统文件修复]", "sfc /scannow");
                break;
            case 0:
                break;
            default:
                cout << "\n无效选项，请重新输入。\n";
                pauseScreen();
                break;
        }
    }
}

/* ---------------------------------------------------------------------
 *  十一、日常工具箱
 * ------------------------------------------------------------------- */

void openWebsite(const wchar_t* url, const char* name) {
    cout << "\n正在打开 " << name << " ...\n";
    if (!shellOpen(url)) {
        cout << "启动浏览器失败，你可以手动访问："
             << narrowFromWide(url) << "\n";
    }
    pauseScreen();
}

// 全部走系统默认浏览器
// 注意：这些站点均为第三方，程序只负责启动浏览器，不读取、不收集任何数据
void dailyToolbox() {
    int choice = -1;
    while (!g_inputClosed && choice != 0) {
        clearScreen();
        printSection("日常工具箱");
        cout << "注意：以下网站均为第三方站点，本程序不对其内容负责。\n";
        cout << " 1. 打开 Steam（商店首页）\n";             // store.steampowered.com
        cout << " 2. 打开洛谷（算法题库）\n";               // www.luogu.com.cn
        cout << " 3. 打开外设检测（鼠标/键盘测试）\n";     // www.pcbox.tech
        cout << " 4. 打开必应翻译（中英互译）\n";           // cn.bing.com/translator
        cout << " 5. 打开必应搜索\n";                       // cn.bing.com
        cout << " 6. 打开哔哩哔哩\n";                       // www.bilibili.com
        cout << " 7. 打开 GitHub\n";                        // github.com
        cout << " 8. 打开网易云音乐（网页版）\n";           // music.163.com
        cout << " 0. 返回主菜单\n";
        printRule(32);
        choice = readInt("请输入选项: ");

        switch (choice) {
            case 1:
                openWebsite(L"https://store.steampowered.com", "Steam 商店");
                break;
            case 2:
                openWebsite(L"https://www.luogu.com.cn/", "洛谷");
                break;
            case 3:
                openWebsite(L"https://www.pcbox.tech/", "外设检测站");
                break;
            case 4:
                // setlang=zh-cn 让页面直接以中文界面打开
                openWebsite(L"https://cn.bing.com/translator?setlang=zh-cn",
                            "必应翻译");
                break;
            case 5:
                openWebsite(L"https://cn.bing.com/", "必应搜索");
                break;
            case 6:
                openWebsite(L"https://www.bilibili.com/", "哔哩哔哩");
                break;
            case 7:
                openWebsite(L"https://github.com/", "GitHub");
                break;
            case 8:
                openWebsite(L"https://music.163.com/", "网易云音乐");
                break;
            case 0:
                break;
            default:
                cout << "\n无效选项，请重新输入。\n";
                pauseScreen();
                break;
        }
    }
}

/* ---------------------------------------------------------------------
 *  十二、关于作者
 * ------------------------------------------------------------------- */

void aboutPage() {
    clearScreen();
    printSection("关于");
    cout << "企鹅工具箱 —— 一个用 C++ 写的 Windows 控制台小工具箱\n";
    cout << "作者 B 站主页：https://space.bilibili.com/3494354068965964\n\n";
    cout << "幸运值说明：\n";
    cout << "  · 每天第一次启动本程序可以签到，领取 " << kSignMin
         << "~" << kSignMax << " 点幸运值；\n";
    cout << "  · 在“幸运值查询”里抽到运势 100，巨型企鹅会留下 "
         << kPerfectGift << " 点幸运值；\n";
    cout << "  · 幸运值可以在“企鹅小铺”里消费，买到的鱼可以投喂大企鹅；\n";
    cout << "  · 小铺里还能和我交谈，问他点什么都不会收费。\n\n";

    cout << "存档说明：\n";
    cout << "  · 幸运值、头衔、投喂次数、主题都会自动存档；\n";
    cout << "  · 存档文件：" << profileFile() << "\n";
    cout << "  · 想从头再来，可用主菜单的“重置存档”（需两次确认）。\n\n";

    if (askYesNo("要打开作者的 B 站主页吗？")) {
        if (!shellOpen(L"https://space.bilibili.com/3494354068965964")) {
            cout << "启动浏览器失败。\n";
        }
    }
    pauseScreen();
}

/* ---------------------------------------------------------------------
 *  十三、欢迎页 / 主菜单
 * ------------------------------------------------------------------- */
void showMainMenu(const Profile& profile, const string& userName,
                  bool isNewPlayer) {
    clearScreen();
    printRule();
    cout << "            企鹅工具箱\n";
    printRule();
    cout << "  欢迎，" << userName << "\n";
    cout << "  幸运值：" << profile.lucky
         << "    头衔：" << titleName(profile.title) << "\n";
    cout << "  主题：" << kThemes[profile.theme].name
         << "    权限：" << (g_elevated ? "管理员" : "普通用户") << "\n";
    if (isNewPlayer) {
        cout << "  （首次启动，已赠送 " << kInitLucky << " 点幸运值）\n";
    }
    if (g_signedToday) {
        cout << "  今日签到：+" << g_signBonus << " 幸运值\n";
    } else {
        cout << "  今日签到：已完成\n";
    }
    printRule();
    cout << "声明：本工具仅限 Windows 使用，部分功能需要管理员权限。\n";
    cout << "-------------------------------------\n";
    cout << " 1. 系统工具箱\n";
    cout << " 2. 日常工具箱\n";
    cout << " 3. 幸运值查询\n";
    cout << " 4. 更换主题\n";
    cout << " 5. 企鹅小铺（幸运值消费）\n";
    cout << " 6. 重置存档\n";
    cout << " 7. 关于作者\n";
    cout << " 0. 退出\n";
    printRule();
}

}
/* =====================================================================
 *  主程序
 * ===================================================================== */

int main() {
    SetConsoleTitleW(wideFromNarrow("企鹅工具箱").c_str());
    setConsoleEncoding();
    g_elevated = checkElevated();
    const string userName = windowsUserName();
    Profile profile = loadProfile();
    const bool isNewPlayer = profile.fresh;
    if (isNewPlayer) profile.lucky = kInitLucky;
    applyTheme(profile.theme);
    g_signedToday = doDailySign(profile);
    int choice = -1;
    bool showNewPlayerHint = isNewPlayer;
    while (!g_inputClosed && choice != 0) {
        showMainMenu(profile, userName, showNewPlayerHint);
        showNewPlayerHint = false;
        choice = readInt("请输入选项: ");
        switch (choice) {
            case 1:
                systemToolbox();// 系统查询与修复
                break;
            case 2:
                dailyToolbox();// 常用网站
                break;
            case 3:
                queryLucky(profile);// 运势查询（可能加幸运值）
                break;
            case 4:
                themeMenu(profile);// 配色
                break;
            case 5:
                openShop(profile);// 花费幸运值
                break;
            case 6:
                //重置成功后把界面当回新玩家
                if (resetProfile(profile)) showNewPlayerHint = true;
                break;
            case 7:
                aboutPage();// 说明页+作者主页
                break;
            case 0:
                break;// 退出
            default:
                cout << "\n无效选项，请重新输入。\n";
                pauseScreen();
                break;
        }
    }

    cout << "\n感谢使用企鹅工具箱，再见！\n";
    return 0;
}
