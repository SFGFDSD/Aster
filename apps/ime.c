#include "aster.h"
/* Offline phonetic input. Unihan data is loaded only after the first keystroke.
 * GTK text goes through WebKit's input-method commit signal, never through JS. */
static GHashTable *dict;
static char syllable[48];
static int page;
static const struct {
    const char *spell, *word;
} phrase[] = {{"nihao", "你好"},
              {"shijie", "世界"},
              {"nihaoshijie", "你好世界"},
              {"ceshi", "测试"},
              {"zhongwen", "中文"},
              {"zhongguo", "中国"},
              {"wode", "我的"},
              {"zuopin", "作品"},
              {"wodezuopin", "我的作品"},
              {"wenjian", "文件"},
              {"wenjianjia", "文件夹"},
              {"xinjian", "新建"},
              {"xinwenjianjia", "新文件夹"},
              {"denglang", "灯廊"},
              {"zhuomian", "桌面"},
              {"shouye", "首页"},
              {"biji", "笔记"},
              {"jintian", "今天"},
              {"mingtian", "明天"},
              {"wangye", "网页"},
              {"dianying", "电影"},
              {"shoucang", "收藏"},
              {"shengyin", "声音"},
              {"liulanqi", "浏览器"},
              {"shezhi", "设置"},
              {"shuru", "输入"},
              {"shurufa", "输入法"},
              {"jilu", "记录"},
              {"tupian", "图片"},
              {"yingyong", "应用"},
              {"tianqi", "天气"},
              {"xiazai", "下载"},
              {"gongzuo", "工作"},
              {"caozuo", "操作"},
              {"xitong", "系统"},
              {"caozuoxitong", "操作系统"},
              {"pinyin", "拼音"},
              {"jihua", "计划"},
              {"shijian", "时间"},
              {"fanhui", "返回"},
              {"shuju", "数据"},
              {"xingchen", "星辰"},
              {"xingban", "星板"},
              {"jianjie", "简介"},
              {"gaijin", "改进"},
              {"zhihui", "智慧"},
              {"dingyi", "定义"},
              {"baocun", "保存"},
              {"gengxin", "更新"},
              {"beijing", "北京"},
              {"xianggang", "香港"},
              {"yinle", "音乐"},
              {"shipin", "视频"},
              {"gaoji", "高级"},
              {"gongju", "工具"},
              {"ziji", "自己"},
              {"xiexie", "谢谢"},
              {"wanan", "晚安"},
              {"pengyou", "朋友"},
              {"kaishi", "开始"},
              {"sousuo", "搜索"},
              {"jiasu", "加速"},
              {"dakai", "打开"},
              {"sheji", "设计"},
              {"qingdan", "清单"}};
static void load(void) {
    if (dict)
        return;
    dict = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    FILE *f = fopen("/system/pinyin.tsv", "r");
    if (!f)
        return;
    char line[8192];
    while (fgets(line, sizeof line, f)) {
        char *p = strchr(line, '\t');
        if (!p)
            continue;
        *p++ = 0;
        g_strchomp(p);
        g_hash_table_replace(dict, g_strdup(line), g_strdup(p));
    }
    fclose(f);
}
static int candidates(int n, char *out) {
    const char *s = g_hash_table_lookup(dict, syllable);
    int j = 0;
    for (int i = 0; i < COUNT(phrase); i++)
        if (EQ(syllable, phrase[i].spell)) {
            if (n == j) {
                g_strlcpy(out, phrase[i].word, 60);
                return 1;
            }
            j++;
        }
    if (s && n - j < g_utf8_strlen(s, -1)) {
        const char *start = g_utf8_offset_to_pointer(s, n - j);
        int l = g_utf8_next_char(start) - start;
        memcpy(out, start, l);
        out[l] = 0;
        return 1;
    }
    return 0;
}
void reset_ime(void) {
    page = 0;
    syllable[0] = 0;
    dirty = 1;
}
int composing(void) {
    return *syllable != 0;
}
static void emit(const char *s) {
    int w = front();
    if (!editing && !menu && !dlg.action && webwin(w)) {
        Tab *t = view_for(w);
        if (t && t->view) {
            WebKitInputMethodContext *im = webkit_web_view_get_input_method_context(t->view);
            if (im) {
                g_signal_emit_by_name(im, "committed", s);
                web_input_fence(t);
            }
        }
        return;
    }
    for (; *s; s = g_utf8_next_char(s))
        key_to_field(gdk_unicode_to_keyval(g_utf8_get_char(s)), 0);
}
int ime_press(guint sym) {
    if (!editing && !webwin(front()) && !*syllable)
        return 0;
    if (sym >= 'a' && sym <= 'z') {
        load();
        int n = strlen(syllable);
        if (n < 40) {
            syllable[n] = sym;
            syllable[n + 1] = 0;
        }
        page = 0;
        dirty = 1;
        return 1;
    }
    if (!*syllable)
        return 0;
    char word[64];
    if (sym == GDK_KEY_Escape)
        reset_ime();
    else if (sym == GDK_KEY_BackSpace)
        syllable[strlen(syllable) - 1] = 0, page = 0;
    else if (sym == '-' || sym == GDK_KEY_Page_Up)
        page = MAX(0, page - 1);
    else if (sym == '=' || sym == GDK_KEY_Page_Down) {
        if (candidates((page + 1) * 7, word))
            page++;
    } else if (sym == GDK_KEY_space || sym == GDK_KEY_Return || (sym >= '1' && sym <= '7')) {
        int ix = page * 7 + (sym == GDK_KEY_space ? 0 : sym - '1');
        if (sym == GDK_KEY_Return || !candidates(ix, word))
            STR(word, syllable);
        reset_ime();
        emit(word);
    } else
        return 0;
    dirty = 1;
    return 1;
}
void paint_ime(void) {
    if (!*syllable)
        return;
    int w = 530, x = CLAMP(mx - 35, 10, MW() - w - 9), y = my > MH() / 2 ? my - 102 : my + 34;
    rect(x, y, w, 79, 9, PANEL, 1);
    border(x, y, w, 79, 9, ACCENT, 1);
    label(syllable, x + 15, y + 20, 375, 15, 1, ACCENT, -1);
    label("−  上页     =  下页", x + w - 148, y + 20, 134, 12, 0, DIM, 1);
    int xx = x + 13;
    for (int i = 0; i < 7; i++) {
        char word[64], text[90];
        if (!candidates(7 * page + i, word))
            break;
        FMT(text, "%d  %s", i + 1, word);
        int l = measure(text, 16, 0) + 20;
        if (!i)
            rect(xx, y + 38, l, 31, 5, TINT, 1);
        label(text, xx + 9, y + 53, l - 10, 16, 0, i ? INK : ACCENT, -1);
        xx += l;
    }
}
