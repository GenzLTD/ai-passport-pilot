// components/verse_life/src/verse_content.c
// The offline curated verse set.
//
// All verses are public-domain classical Chinese poetry; only the framing
// labels, option results and axis weights are original text.
//
// Review decision (issue #10): the offline curated set is authoritative for
// v0.1.0. The cloud refresh path is a later Settings action and is not
// implemented here; this file is the compiled-in truth.
//
// A later refresh may replace this table, but it must keep the same shape:
// three options per node, at least two unconditional options, and chain
// prerequisites that resolve.
//
// Table rules the host test enforces:
//   * every node carries 2 or 3 usable options and at least two of them are
//     unconditional (no stat gate);
//   * at most one option per node is gated, so a node never dead-ends;
//   * `risk` marks an option that costs a stat, matching its negative delta;
//   * the age window keeps a node out of reach before or after its stage;
//   * the chain nodes share one chain id and step up 1, 2, 3.
#include "verse_life.h"

#include <string.h>

// Bit flags granted by options.
#define VL_FLAG_STUDY   (UINT64_C(1) << 0)
#define VL_FLAG_TRAVEL  (UINT64_C(1) << 1)
#define VL_FLAG_WEALTH  (UINT64_C(1) << 2)
#define VL_FLAG_FRIEND  (UINT64_C(1) << 3)
#define VL_FLAG_CRAFT   (UINT64_C(1) << 4)
#define VL_FLAG_CALM    (UINT64_C(1) << 5)

// --- node table ------------------------------------------------------------
static const VlVerseEvent VL_EVENTS[] = {
    {
        "jingyesi", "静夜思", "床前明月光，疑是地上霜。举头望明月，低头思故乡。",
        "李白", "唐", "思乡", 8u, 40u, 0u, -1, 0u, 0u, 0u,
        {
            { "举头望月", "望久了，月亮成了远方", "夜里抬头的那一眼", "gaze_up_at_moon", { 0, 0, 3, 2 }, { 2, 0, 0, 0, 1, 2 }, VL_FLAG_STUDY, -1, 0u, 0u },
            { "低头思乡", "低头时，想的是灶台和旧屋", "低头的那一刻", "bow_and_remember_home", { 0, 0, 1, 3 }, { 0, 1, 0, 3, 0, 0 }, VL_FLAG_FRIEND, VL_STAT_RELATIONS, 4u, 0u },
            { "披衣看霜", "把霜当作远方来看", "白得像雪，也像别的", "wear_coat_and_watch_frost", { 1, 0, 2, 0 }, { 0, 2, 0, 0, 1, 1 }, VL_FLAG_CALM, -1, 0u, 0u },
        },
    },
    {
        "chunxiao", "春晓", "春眠不觉晓，处处闻啼鸟。夜来风雨声，花落知多少。",
        "孟浩然", "唐", "惜春", 8u, 40u, 1u, -1, 0u, 0u, 0u,
        {
            { "闻鸟啼", "醒来的第一声，是别人世界的声音", "清晨的啼声", "hear_birds", { 1, 0, 2, 2 }, { 1, 0, 0, 2, 2, 0 }, VL_FLAG_FRIEND, -1, 0u, 0u },
            { "听风雨", "夜里没睡好，却没觉得亏", "夜里的风声", "listen_to_wind_and_rain", { -1, 0, 2, 0 }, { 0, 1, 0, 0, 1, 1 }, VL_FLAG_CALM, -1, 0u, 1u },
            { "数落花", "醒来第一件事是数还剩多少", "地上的花瓣", "count_fallen_blossoms", { 0, -1, 3, 0 }, { 2, 0, 0, 0, 0, 0 }, VL_FLAG_STUDY, VL_STAT_LEARNING, 4u, 1u },
        },
    },
    {
        "denggueqiao", "登鹳雀楼", "白日依山尽，黄河入海流。欲穷千里目，更上一层楼。",
        "王之涣", "唐", "进取", 10u, 50u, 2u, -1, 0u, 0u, 0u,
        {
            { "更上一层", "再走一层，看得更远", "多爬的那半层", "one_more_flight_of_stairs", { 0, 2, 3, 0 }, { 2, 0, 2, 0, 0, 2 }, VL_FLAG_CRAFT, VL_STAT_MONEY, 4u, 0u },
            { "看黄河", "水一直往前，不问去处", "河的方向", "watch_the_yellow_river", { 0, 1, 2, 0 }, { 1, 0, 1, 0, 0, 3 }, VL_FLAG_TRAVEL, -1, 0u, 0u },
            { "停在原处", "看完就下来，脚不酸", "下来的路", "stay_where_you_are", { 1, 0, 1, 1 }, { 0, 0, 0, 1, 1, 0 }, VL_FLAG_CALM, -1, 0u, 0u },
        },
    },
    {
        "chunjianghuayueye", "春江花月夜", "江流宛转绕芳甸，月照花林皆似霰。",
        "张若虚", "唐", "浩渺", 12u, 60u, 3u, -1, 0u, 0u, 0u,
        {
            { "随江流", "跟着水走，不算漂泊", "一段水程", "follow_the_river", { 0, 1, 2, 1 }, { 0, 0, 1, 1, 0, 3 }, VL_FLAG_TRAVEL, VL_STAT_MONEY, 4u, 0u },
            { "月下看花", "月光下的花，比白天更像花", "那晚的花", "watch_flowers_by_moonlight", { 1, 0, 2, 2 }, { 1, 2, 0, 1, 1, 1 }, VL_FLAG_CRAFT, -1, 0u, 0u },
            { "只记月色", "忘了花，只记得亮", "一片白", "remember_only_the_moonlight", { 0, 0, 1, 0 }, { 2, 0, 0, 0, 0, 2 }, VL_FLAG_CALM, -1, 0u, 0u },
        },
    },
    {
        "shuidiao", "水调歌头", "人有悲欢离合，月有阴晴圆缺，此事古难全。",
        "苏轼", "宋", "离合", 14u, 70u, 4u, -1, 0u, 0u, 0u,
        {
            { "但愿人长久", "把离别说成一件好事", "一句劝人的话", "wish_people_longevity", { 0, 0, 1, 3 }, { 1, 0, 0, 3, 1, 0 }, VL_FLAG_FRIEND, -1, 0u, 0u },
            { "高处不胜寒", "站得高，代价是冷", "高处的风", "stand_high_and_feel_the_cold", { -1, 1, 2, -1 }, { 2, 0, 2, 0, 0, 2 }, VL_FLAG_WEALTH, VL_STAT_HEALTH, 4u, 1u },
            { "起舞弄清影", "一个人的时候也舞一跳", "一个人的舞", "dance_with_own_shadow", { 1, 0, 1, 0 }, { 0, 3, 0, 0, 3, 0 }, VL_FLAG_CRAFT, -1, 0u, 0u },
        },
    },
    {
        "chile", "敕勒歌", "敕勒川，阴山下。天似穹庐，笼盖四野。天苍苍，野茫茫，风吹草低见牛羊。",
        "北朝民歌", "南北朝", "辽阔", 12u, 60u, 5u, -1, 0u, 0u, VL_FLAG_TRAVEL,
        {
            { "见牛羊", "草低下去，才看见东西", "草低的那一刻", "see_cattle_and_sheep", { 1, 2, 1, 1 }, { 0, 1, 2, 0, 1, 1 }, VL_FLAG_WEALTH, VL_STAT_MONEY, 4u, 0u },
            { "看穹庐", "天像顶帐篷，住在下面就安心", "像帐篷的天", "look_at_the_sky_tent", { 0, 1, 1, 2 }, { 0, 1, 0, 2, 1, 2 }, VL_FLAG_CALM, -1, 0u, 0u },
            { "踏野", "走到草里，鞋湿了也不管", "野里的路", "walk_into_the_wild", { 1, 0, 2, 0 }, { 0, 2, 0, 0, 1, 3 }, VL_FLAG_TRAVEL, -1, 0u, 0u },
        },
    },
    {
        "xilinbi", "题西林壁", "横看成岭侧成峰，远近高低各不同。",
        "苏轼", "宋", "视角", 16u, 80u, 6u, -1, 0u, 0u, 0u,
        {
            { "换个角度", "同一件事，换个方向就不一样", "绕到山后", "see_from_another_angle", { 0, 1, 4, 1 }, { 3, 0, 0, 0, 1, 2 }, VL_FLAG_STUDY, VL_STAT_LEARNING, 4u, 0u },
            { "认定一峰", "就看这一座，不看别的", "选中的峰", "fix_on_one_peak", { 0, 2, 1, 0 }, { 1, 0, 3, 0, 0, 0 }, VL_FLAG_WEALTH, -1, 0u, 0u },
            { "看远看近", "远近各是一样好看", "两种距离", "look_far_and_near", { 0, 0, 2, 2 }, { 2, 1, 0, 1, 1, 2 }, VL_FLAG_CALM, -1, 0u, 0u },
        },
    },
    {
        "jiangnanchun", "江南春", "千里莺啼绿映红，水村山郭酒旗风。",
        "杜牧", "唐", "江南", 15u, 70u, 7u, -1, 0u, 0u, 0u,
        {
            { "沿村走", "村子一个接一个", "水边的村子", "walk_along_the_villages", { 0, 2, 2, 2 }, { 0, 1, 1, 2, 1, 2 }, VL_FLAG_TRAVEL, -1, 0u, 0u },
            { "看酒旗", "风一吹，旗子替你招手", "招手的旗", "watch_the_wine_flags", { 0, 2, 1, 2 }, { 0, 1, 2, 1, 2, 0 }, VL_FLAG_WEALTH, VL_STAT_MONEY, 4u, 0u },
            { "听莺啼", "鸟叫得密，说明春天深了", "密密的鸟声", "listen_to_orioles", { 1, 0, 2, 1 }, { 1, 0, 0, 2, 2, 1 }, VL_FLAG_FRIEND, -1, 0u, 0u },
        },
    },
    {
        "changxixing", "长歌行", "少壮不努力，老大徒伤悲。",
        "汉乐府", "汉", "惜时", 14u, 70u, 8u, -1, 0u, 0u, 0u,
        {
            { "趁年少做事", "现在做，比以后做省力", "早起的那些天", "work_while_young", { 0, 3, 4, 0 }, { 2, 1, 2, 0, 0, 1 }, VL_FLAG_STUDY, VL_STAT_HEALTH, 4u, 0u },
            { "慢慢来", "晚一点没关系，走得稳", "稳的那一步", "go_slow_and_steady", { 1, 0, 1, 1 }, { 0, 2, 0, 1, 1, 0 }, VL_FLAG_CALM, -1, 0u, 0u },
            { "结伴同行", "有人一起，才走得远", "同行的人", "walk_with_companions", { 0, 1, 2, 3 }, { 1, 0, 0, 3, 1, 0 }, VL_FLAG_FRIEND, -1, 0u, 0u },
        },
    },
    {
        "minnong", "悯农", "锄禾日当午，汗滴禾下土。谁知盘中餐，粒粒皆辛苦。",
        "李绅", "唐", "节俭", 13u, 70u, 9u, -1, 0u, 0u, VL_FLAG_WEALTH,
        {
            { "亲手做", "自己流过汗，才知道值多少", "手上的汗", "do_it_by_hand", { 1, 2, 3, 0 }, { 1, 3, 0, 0, 0, 0 }, VL_FLAG_CRAFT, VL_STAT_HEALTH, 5u, 0u },
            { "省着用", "用得省，够用很久", "省下来的", "use_it_sparingly", { 0, 3, 1, 0 }, { 0, 1, 3, 0, 0, 0 }, VL_FLAG_WEALTH, -1, 0u, 0u },
            { "请人吃饭", "把这份辛苦分出去", "一桌饭", "share_the_meal", { 0, -1, 1, 3 }, { 0, 1, 0, 3, 2, 0 }, VL_FLAG_FRIEND, -1, 0u, 1u },
        },
    },
    {
        "songyuaner", "送元二使安西", "劝君更尽一杯酒，西出阳关无故人。",
        "王维", "唐", "送别", 16u, 80u, 10u, -1, 0u, 0u, VL_FLAG_TRAVEL,
        {
            { "再喝一杯", "多说一句是一句", "最后一杯", "one_more_cup", { 0, -1, 0, 3 }, { 0, 0, 0, 3, 2, 0 }, VL_FLAG_FRIEND, -1, 0u, 1u },
            { "就此别过", "干脆些走，不拖累彼此", "转身", "leave_cleanly", { 1, 0, 1, -2 }, { 1, 0, 1, 0, 0, 2 }, VL_FLAG_TRAVEL, -1, 0u, 1u },
            { "记下他的样子", "人走了，样子留下", "记住的脸", "remember_their_face", { 0, 0, 2, 2 }, { 2, 1, 0, 2, 1, 0 }, VL_FLAG_STUDY, VL_STAT_LEARNING, 4u, 0u },
        },
    },
    {
        "fengqiao", "枫桥夜泊", "月落乌啼霜满天，江枫渔火对愁眠。",
        "张继", "唐", "夜泊", 20u, 90u, 11u, -1, 0u, 0u, 0u,
        {
            { "守着火", "有火就不算太冷", "那点渔火", "keep_the_fire", { 1, 0, 1, 0 }, { 0, 2, 0, 1, 1, 0 }, VL_FLAG_CALM, VL_STAT_HEALTH, 4u, 0u },
            { "枕江而眠", "听着水声睡着", "江上的夜", "sleep_by_the_river", { 1, 0, 2, 0 }, { 1, 0, 0, 0, 1, 2 }, VL_FLAG_CRAFT, -1, 0u, 0u },
            { "对愁眠", "愁也睡，醒了更愁", "睁着的眼", "lie_awake_in_worry", { -1, 0, 1, 0 }, { 2, 0, 0, 0, 0, 1 }, 0u, -1, 0u, 1u },
        },
    },
    {
        "zhuguang", "烛光", "一支烛，照见半张桌，几个人。",
        "佚名", "佚名", "夜谈", 18u, 90u, 12u, 0u, 1u, VL_FLAG_FRIEND, 0u,
        {
            { "添一点蜡", "光再亮些，话说得更深", "添的那截", "add_more_wax", { 0, -1, 2, 3 }, { 0, 1, 0, 3, 1, 0 }, VL_FLAG_FRIEND, -1, 0u, 1u },
            { "谈到天亮", "舍不得散", "散得很晚的夜", "talk_until_dawn", { -1, -1, 1, 3 }, { 1, 0, 0, 3, 3, 0 }, VL_FLAG_FRIEND, -1, 0u, 1u },
            { "记下说的话", "明天会忘，先写下来", "写满的纸", "write_down_what_was_said", { 0, 0, 4, 1 }, { 3, 0, 0, 1, 0, 0 }, VL_FLAG_STUDY, VL_STAT_LEARNING, 5u, 0u },
        },
    },
    {
        "shanju", "山居", "空山新雨后，天气晚来秋。明月松间照，清泉石上流。",
        "王维", "唐", "山居", 20u, 90u, 13u, 0u, 2u, VL_FLAG_CALM | VL_FLAG_CRAFT, 0u,
        {
            { "听泉", "水声比人声省力", "石上的水", "listen_to_the_spring", { 1, 0, 2, 0 }, { 0, 2, 0, 0, 1, 1 }, VL_FLAG_CRAFT, -1, 0u, 0u },
            { "看月", "月从松针缝里漏下来", "松间的月", "watch_the_moon", { 1, 0, 1, 1 }, { 1, 2, 0, 1, 1, 0 }, VL_FLAG_CALM, -1, 0u, 0u },
            { "住下来", "不走了，把山当家", "山里的家", "stay_and_live_there", { 1, -1, 3, 1 }, { 2, 3, 0, 1, 0, 2 }, VL_FLAG_CRAFT, VL_STAT_HEALTH, 4u, 1u },
        },
    },
    {
        "gengshangyiceng", "更上一层楼", "欲穷千里目，更上一层楼。",
        "王之涣", "唐", "进取", 22u, 99u, 14u, 0u, 3u, VL_FLAG_CRAFT, 0u,
        {
            { "再上一层", "还能再上一层", "半层", "one_more_flight_of_stairs", { 0, 3, 3, 0 }, { 3, 0, 2, 0, 0, 2 }, VL_FLAG_CRAFT, VL_STAT_MONEY, 5u, 0u },
            { "回头看", "看看已经走了多远", "回头的距离", "look_back", { 0, 1, 2, 1 }, { 2, 0, 1, 1, 1, 1 }, VL_FLAG_STUDY, -1, 0u, 0u },
            { "约人同登", "一个人登没意思", "同登的人", "invite_someone_to_climb", { 0, 1, 2, 3 }, { 1, 0, 1, 3, 2, 0 }, VL_FLAG_FRIEND, -1, 0u, 0u },
        },
    },
};

static const uint16_t VL_EVENT_COUNT =
    (uint16_t)(sizeof(VL_EVENTS) / sizeof(VL_EVENTS[0]));

// --- persona cards ---------------------------------------------------------
// One card per ending. The ending is derived from the dominant axis, with a
// balanced case for lives that did not commit to one direction.
static const VlPersonaCard VL_PERSONAS[] = {
    { "书山有路勤为径", "韩愈", "唐", { 3, 0, 0, 0, 0, 1 }, "读进去的人，走得慢但走得远" },
    { "不教胡马度阴山", "辛弃疾", "宋", { 0, 0, 0, 1, 0, 3 }, "守得住的人，身边总有人" },
    { "春风又绿江南岸", "王安石", "宋", { 1, 2, 1, 0, 0, 1 }, "动手的人，改变了手边的世界" },
    { "千磨万击还坚劲", "郑燮", "清", { 0, 3, 0, 0, 0, 1 }, "扛得住的人，硬得可爱" },
    { "人生得意须尽欢", "李白", "唐", { 0, 0, 0, 0, 3, 1 }, "活得开的人，走到哪儿都热闹" },
    { "长风破浪会有时", "李白", "唐", { 1, 0, 1, 0, 0, 3 }, "走得远的人，早就习惯了出发" },
};

static const uint16_t VL_PERSONA_COUNT =
    (uint16_t)(sizeof(VL_PERSONAS) / sizeof(VL_PERSONAS[0]));

const VlVerseEvent *vl_content_event(uint16_t index)
{
    return index < VL_EVENT_COUNT ? &VL_EVENTS[index] : NULL;
}

uint16_t vl_content_count(void)
{
    return VL_EVENT_COUNT;
}

const VlPersonaCard *vl_persona_for_ending(unsigned ending)
{
    return ending < VL_PERSONA_COUNT ? &VL_PERSONAS[ending] : NULL;
}

const char *vl_content_event_id(uint16_t index)
{
    const VlVerseEvent *event = vl_content_event(index);
    return event != NULL ? event->id : NULL;
}

const char *vl_content_option_id(uint16_t index, unsigned option)
{
    const VlVerseEvent *event = vl_content_event(index);
    if (event == NULL || option >= VL_OPTION_COUNT) {
        return NULL;
    }
    return event->options[option].label_id;
}

// --- MBTI bias -------------------------------------------------------------
// Sixteen types mapped onto the six axes. Each entry is a small signed bias
// applied at the start of a life; the values stay well inside the stat range.
bool vl_mbti_bias(const char *mbti, int8_t bias[VL_AXIS_COUNT])
{
    if (mbti == NULL || bias == NULL) {
        return false;
    }
    const size_t len = strlen(mbti);
    if (len != 4u) {
        return false;
    }

    // Normalise to upper case so both "intj" and "INTJ" work.
    char type[5];
    for (size_t i = 0; i < 4u; i++) {
        char c = mbti[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            return false;
        }
        type[i] = c;
    }
    type[4] = '\0';

    static const struct {
        const char *type;
        int8_t bias[VL_AXIS_COUNT];
    } TABLE[] = {
        { "INTJ", { 2, 0, 0, 0, 0, 1 } },
        { "INTP", { 2, 0, 0, 0, 1, 2 } },
        { "ENTJ", { 1, 0, 2, 0, 0, 1 } },
        { "ENTP", { 1, 1, 1, 0, 2, 1 } },
        { "INFJ", { 1, 0, 0, 2, 0, 1 } },
        { "INFP", { 1, 1, 0, 2, 1, 1 } },
        { "ENFJ", { 1, 0, 1, 3, 1, 1 } },
        { "ENFP", { 1, 1, 1, 2, 2, 1 } },
        { "ISTJ", { 1, 1, 1, 0, 0, 0 } },
        { "ISFJ", { 0, 1, 0, 2, 0, 0 } },
        { "ESTJ", { 0, 1, 3, 1, 0, 1 } },
        { "ESFJ", { 0, 1, 1, 3, 1, 0 } },
        { "ISTP", { 1, 2, 1, 0, 0, 1 } },
        { "ISFP", { 0, 3, 0, 2, 1, 0 } },
        { "ESTP", { 0, 2, 3, 1, 2, 1 } },
        { "ESFP", { 0, 2, 1, 3, 3, 0 } },
    };

    for (size_t i = 0; i < sizeof(TABLE) / sizeof(TABLE[0]); i++) {
        if (strcmp(TABLE[i].type, type) == 0) {
            memcpy(bias, TABLE[i].bias, sizeof(TABLE[i].bias));
            return true;
        }
    }
    return false;
}

// --- labels ----------------------------------------------------------------
const char *vl_flag_label(uint64_t flag)
{
    switch (flag) {
    case VL_FLAG_STUDY:  return "学问";
    case VL_FLAG_TRAVEL: return "远行";
    case VL_FLAG_WEALTH: return "财货";
    case VL_FLAG_FRIEND: return "知交";
    case VL_FLAG_CRAFT:  return "手艺";
    case VL_FLAG_CALM:   return "静心";
    default: return NULL;
    }
}

const char *vl_stat_label(unsigned stat)
{
    switch (stat) {
    case VL_STAT_HEALTH:    return "健康";
    case VL_STAT_MONEY:     return "财货";
    case VL_STAT_LEARNING:  return "学问";
    case VL_STAT_RELATIONS: return "情谊";
    default: return NULL;
    }
}

const char *vl_axis_label(unsigned axis)
{
    switch (axis) {
    case VL_AXIS_SCHOLAR:  return "书卷";
    case VL_AXIS_ARTISAN:  return "手艺";
    case VL_AXIS_TRADER:   return "商道";
    case VL_AXIS_KIND:     return "仁心";
    case VL_AXIS_HUMOR:    return "诙谐";
    case VL_AXIS_EXPLORER: return "远行";
    default: return NULL;
    }
}
