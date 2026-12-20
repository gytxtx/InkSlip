#include "i18n.h"

#include <cstddef>

namespace ui {

namespace {

constexpr size_t kStrCount = static_cast<size_t>(StrId::kCount);

// Column 0: Simplified Chinese (UTF-8), Column 1: English (ASCII)
const char* const kStrings[kStrCount][2] = {
    // Mode select
    {"模式选择", "MODE SELECT"},
    {"文件", "Files"},
    {"时钟", "Clock"},
    {"天气", "Weather"},
    {"传书", "Sync"},
    {"设置", "Setup"},
    {"上次阅读", "Last Read"},
    {"中键/右键:切换  长按右:进入", "MID/RIGHT:Move  Hold R:Open"},

    // Reader menu
    {"目录", "TOC"},
    {"跳转", "Jump"},
    {"排版", "Type"},
    {"书库", "Books"},
    {"书签", "Mark"},

    // Reader & Quick Sleep
    {"书籍", "Book"},
    {"第1章 预览", "Ch.1 Preview"},
    {"快速休眠", "Quick Sleep"},
    {"进度已保存，准备进入休眠", "Progress saved. DeepSleep ready."},
    {"取消", "Stay"},
    {"休眠", "Sleep"},
    {"电量 <3.3V 休眠", "Low Battery Sleep"},
    {"按键恢复开机", "Press Reset to wake"},

    // Library / File Manager
    {"文件管理", "FILES"},
    {"暂无文件 (SD:%s)", "No files (SD:%s)"},
    {"请将 UTF-8 书籍放入 SD 卡", "Put UTF-8 .txt on SD card"},
    {"请检查 FAT32 卡或使用传书", "Check FAT32 SD or use Sync"},
    {"新书", "New"},
    {"[..] 返回上级", "[..] Parent"},
    {"SD 卡", "SD Card"},
    {"内置闪存", "Internal Flash"},
    {"目录", "DIR"},
    {"删除文件", "Delete File"},
    {"确定删除选中的文件？", "Delete selected file?"},
    {"删除", "Delete"},

    // TOC / Chapters
    {"目录", "CHAPTERS"},
    {"未检测到章节", "No chapters detected"},

    // Clock
    {"时钟", "CLOCK"},
    {"室内", "INDOOR"},
    {"室外", "OUTDOOR"},

    // Weather
    {"天气", "WEATHER"},
    {"室内: %s %s", "Indoor: %s %s"},
    {"中键长按: 返回", "MID 0.5-2s: Back"},

    // Web Transfer
    {"无线传书", "WEB TRANSFER"},
    {"热点就绪", "AP Ready"},
    {"手机连接阅读器 Wi-Fi 后访问", "Connect phone to Reader Wi-Fi"},
    {"中键长按: 停止并返回", "MID 0.5-2s: Stop & Back"},
    {"短按:切码  中长按:返回", "KEY:QR  MID:Back"},
    {"密码", "PASS"},
    {"AP 1/2 入网码", "AP 1/2 Wi-Fi"},
    {"AP 2/2 网页码", "AP 2/2 Web"},
    {"STA 网页码", "STA Web"},
    {"正在连接 Wi-Fi...", "Connecting Wi-Fi..."},
    {"Wi-Fi 启动失败", "Wi-Fi start failed"},

    // Settings header & labels
    {"设置", "SETTINGS"},
    {"界面语言", "Language"},
    {"阅读方向", "Orientation"},
    {"字体大小", "Font Size"},
    {"当前字库", "Font"},
    {"排版预设", "Layout Preset"},
    {"全刷间隔", "Full Clean Every"},
    {"底部状态栏", "Status Bar"},
    {"标点避头尾", "CJK Kinsoku"},
    {"英文单词换行", "ASCII Word Wrap"},
    {"自动休眠", "Auto Sleep"},
    {"右键长按2秒", "Right Hold 2s"},
    {"开机默认页", "Boot Page"},
    {"时钟芯片", "RTC Chip"},
    {"时区", "Time Zone"},
    {"中键 +1 小时    右键 +15 分钟", "MID +1 hour    RIGHT +15 min"},
    {"长按中键取消    长按右键保存", "Hold MID to cancel    RIGHT to save"},
    {"右键检测", "Right Key Pin"},
    {"立即全刷", "Full Clean Now"},
    {"设备信息", "Device Info"},
    {"恢复默认", "Reset Config"},
    {"自动翻页", "Auto Turn"},

    // Settings values
    {"简体中文", "简体中文"},
    {"English", "English"},
    {"横屏", "Landscape"},
    {"竖屏", "Portrait"},
    {"%upx", "%upx"},
    {"标准(6行)", "Std(6L)"},
    {"紧凑(7行)", "Cmp(7L)"},
    {"舒适(5行)", "Cmf(5L)"},
    {"大字(4行)", "Lrg(4L)"},
    {"%u页", "%up"},
    {"显示", "Show"},
    {"隐藏", "Hide"},
    {"开启", "On"},
    {"关闭", "Off"},
    {"完整", "Keep"},
    {"折行", "Split"},
    {"%u分", "%um"},
    {"%u秒", "%us"},
    {"休眠", "Sleep"},
    {"传书", "Sync"},
    {"全刷", "Clean"},
    {"模式选择", "Modes"},
    {"继续阅读", "Reader"},
    {"执行", "Run"},
    {"查看", "View"},
    {"自动", "Auto"},

    // Reset confirm dialog
    {"恢复默认设置", "Reset Config"},
    {"确定恢复为默认配置？", "Restore default settings?"},
    {"取消", "Cancel"},
    {"重置", "Reset"},

    // Device info overlay
    {"设备信息", "DEVICE INFO"},
    {"%s v%s  电量:%u%%", "%s v%s  Bat:%u%%"},
    {"SD: %s (%s)", "SD: %s (%s)"},
    {"就绪", "Ready"},
    {"无卡", "None"},
    {"字库: %s", "Font: %s"},
    {"内置", "Built-in"},
    {"内置(16px)", "Built-in 16px"},
    {"应急(12px)", "Basic 12px"},
    {"按任意键关闭", "Any key: Close"},
    {"书签", "Bookmark"},
    {"上次位置", "Previous position"},
    {"阅读进度", "Position"},
    {"保存失败，请检查存储空间", "Save failed. Check storage."},
    {"无法打开文件", "Cannot open file"},
    {"删除失败，请先切换书籍", "Delete failed. Switch books."},
    {"书签已满", "Bookmarks full"},
    {"上一章", "Prev Chapter"},
    {"下一章", "Next Chapter"},
    {"请在传书页同步天气", "Sync weather in Transfer"},

    // Redesigned UI strings
    {"续读", "READ"},
    {"暂无阅读记录", "No recent book"},
    {"打开阅读", "Open & Read"},
    {"启用字库", "Use Font"},
    {"切回内置字库", "Use Built-in Font"},
    {"恢复文件", "Restore File"},
    {"删除文件", "Delete File"},
    {"在读", "Read"},
    {"启用", "Active"},
    {"恢复", "Restore"},
    {"返回上级", "Parent Folder"},
    {"已加书签", "Bookmarked"},
    {"添加书签", "Add Mark"},
    {"按进度跳转", "Progress Slider"},
    {"短按中/右:±5%  长按右:跳", "MID/R:±5%  Hold R:Go"},
    {"短按±5% 长按右跳", "±5% Hold R:Go"},
    {"短按切天气", "KEY:Weather"},
    {"今日", "Day"},
    {"阅读与排版", "Reading & Type"},
    {"电源与交互", "Power & Keys"},
    {"时间与硬件", "Time & Hardware"},
    {"系统与关于", "System & About"},
    {"休眠中", "Sleeping"},
    {"电量低于3.3V，请充电", "Battery <3.3V. Charge USB"},
    {"提示", "Notice"},
};

}  // namespace

const char* tr(Lang lang, StrId id) {
    const size_t idx = static_cast<size_t>(id);
    if (idx >= kStrCount) return "";
    const size_t col = (lang == Lang::kEn) ? 1u : 0u;
    return kStrings[idx][col];
}

}  // namespace ui
