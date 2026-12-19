#pragma once

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>

// Sorted Japanese shinjitai / kyujitai / itaiji -> Simplified Chinese mappings
// empirically measured as missed by Windows LCMapStringEx(L"zh-CN", LCMAP_SIMPLIFIED_CHINESE).
// Ambiguous characters (e.g. 鍊, 弁) are intentionally excluded.
namespace ambs::detail {

struct KanjiPair {
    wchar_t src;
    wchar_t dst;
};

inline constexpr KanjiPair kJapaneseKanjiToSimplified[] = {
    {L'\u4E21', L'\u4E24'}, // 両 -> 两
    {L'\u4E57', L'\u4E58'}, // 乗 -> 乘
    {L'\u4E80', L'\u9F9F'}, // 亀 -> 龟
    {L'\u4E9C', L'\u4E9A'}, // 亜 -> 亚
    {L'\u4ECF', L'\u4F5B'}, // 仏 -> 佛
    {L'\u4EEE', L'\u5047'}, // 仮 -> 假
    {L'\u4F1D', L'\u4F20'}, // 伝 -> 传
    {L'\u4FA1', L'\u4EF7'}, // 価 -> 价
    {L'\u5150', L'\u513F'}, // 児 -> 儿
    {L'\u5186', L'\u5706'}, // 円 -> 圆
    {L'\u51A8', L'\u5BCC'}, // 冨 -> 富
    {L'\u51E6', L'\u5904'}, // 処 -> 处
    {L'\u5264', L'\u5242'}, // 剤 -> 剂
    {L'\u5270', L'\u5269'}, // 剰 -> 剩
    {L'\u52B4', L'\u52B3'}, // 労 -> 劳
    {L'\u52C5', L'\u6555'}, // 勅 -> 敕
    {L'\u52E7', L'\u529D'}, // 勧 -> 劝
    {L'\u52F2', L'\u52CB'}, // 勲 -> 勋
    {L'\u5358', L'\u5355'}, // 単 -> 单
    {L'\u53B3', L'\u4E25'}, // 厳 -> 严
    {L'\u53CE', L'\u6536'}, // 収 -> 收
    {L'\u546A', L'\u5492'}, // 呪 -> 咒
    {L'\u5553', L'\u542F'}, // 啓 -> 启
    {L'\u55B6', L'\u8425'}, // 営 -> 营
    {L'\u565B', L'\u556E'}, // 噛 -> 啮
    {L'\u56E3', L'\u56E2'}, // 団 -> 团
    {L'\u56F2', L'\u56F4'}, // 囲 -> 围
    {L'\u56F3', L'\u56FE'}, // 図 -> 图
    {L'\u570F', L'\u5708'}, // 圏 -> 圈
    {L'\u5727', L'\u538B'}, // 圧 -> 压
    {L'\u585A', L'\u51A2'}, // 塚 -> 冢
    {L'\u5869', L'\u76D0'}, // 塩 -> 盐
    {L'\u5897', L'\u589E'}, // 増 -> 增
    {L'\u58CA', L'\u574F'}, // 壊 -> 坏
    {L'\u58CC', L'\u58E4'}, // 壌 -> 壤
    {L'\u58F1', L'\u58F9'}, // 壱 -> 壹
    {L'\u58F2', L'\u5356'}, // 売 -> 卖
    {L'\u5909', L'\u53D8'}, // 変 -> 变
    {L'\u5968', L'\u5956'}, // 奨 -> 奖
    {L'\u59EB', L'\u59EC'}, // 姫 -> 姬
    {L'\u5B22', L'\u5A18'}, // 嬢 -> 娘
    {L'\u5B9F', L'\u5B9E'}, // 実 -> 实
    {L'\u5BFE', L'\u5BF9'}, // 対 -> 对
    {L'\u5C02', L'\u4E13'}, // 専 -> 专
    {L'\u5C2D', L'\u5C27'}, // 尭 -> 尧
    {L'\u5CEF', L'\u5CF0'}, // 峯 -> 峰
    {L'\u5D8B', L'\u5C9B'}, // 嶋 -> 岛
    {L'\u5DCC', L'\u5CA9'}, // 巌 -> 岩
    {L'\u5DE3', L'\u5DE2'}, // 巣 -> 巢
    {L'\u5E2F', L'\u5E26'}, // 帯 -> 带
    {L'\u5E30', L'\u5F52'}, // 帰 -> 归
    {L'\u5E81', L'\u5385'}, // 庁 -> 厅
    {L'\u5E83', L'\u5E7F'}, // 広 -> 广
    {L'\u5EC3', L'\u5E9F'}, // 廃 -> 废
    {L'\u5F10', L'\u8D30'}, // 弐 -> 贰
    {L'\u5F3E', L'\u5F39'}, // 弾 -> 弹
    {L'\u5F93', L'\u4ECE'}, // 従 -> 从
    {L'\u5FB3', L'\u5FB7'}, // 徳 -> 德
    {L'\u5FB4', L'\u5F81'}, // 徴 -> 征
    {L'\u5FDC', L'\u5E94'}, // 応 -> 应
    {L'\u6075', L'\u60E0'}, // 恵 -> 惠
    {L'\u60A9', L'\u607C'}, // 悩 -> 恼
    {L'\u60AA', L'\u6076'}, // 悪 -> 恶
    {L'\u61D0', L'\u6000'}, // 懐 -> 怀
    {L'\u6226', L'\u6218'}, // 戦 -> 战
    {L'\u622F', L'\u620F'}, // 戯 -> 戏
    {L'\u6238', L'\u6237'}, // 戸 -> 户
    {L'\u623B', L'\u623E'}, // 戻 -> 戾
    {L'\u6255', L'\u62C2'}, // 払 -> 拂
    {L'\u629C', L'\u62D4'}, // 抜 -> 拔
    {L'\u629E', L'\u62E9'}, // 択 -> 择
    {L'\u62DD', L'\u62DC'}, // 拝 -> 拜
    {L'\u62E0', L'\u636E'}, // 拠 -> 据
    {L'\u62E1', L'\u6269'}, // 拡 -> 扩
    {L'\u6319', L'\u4E3E'}, // 挙 -> 举
    {L'\u633F', L'\u63D2'}, // 挿 -> 插
    {L'\u635C', L'\u641C'}, // 捜 -> 搜
    {L'\u63B2', L'\u63ED'}, // 掲 -> 揭
    {L'\u63BB', L'\u6414'}, // 掻 -> 搔
    {L'\u63FA', L'\u6447'}, // 揺 -> 摇
    {L'\u6442', L'\u6444'}, // 摂 -> 摄
    {L'\u6483', L'\u51FB'}, // 撃 -> 击
    {L'\u6589', L'\u9F50'}, // 斉 -> 齐
    {L'\u658E', L'\u658B'}, // 斎 -> 斋
    {L'\u6669', L'\u665A'}, // 晩 -> 晚
    {L'\u6681', L'\u6653'}, // 暁 -> 晓
    {L'\u66A6', L'\u5386'}, // 暦 -> 历
    {L'\u66FD', L'\u66FE'}, // 曽 -> 曾
    {L'\u6804', L'\u8363'}, // 栄 -> 荣
    {L'\u685C', L'\u6A31'}, // 桜 -> 樱
    {L'\u685F', L'\u6808'}, // 桟 -> 栈
    {L'\u691C', L'\u68C0'}, // 検 -> 检
    {L'\u697D', L'\u4E50'}, // 楽 -> 乐
    {L'\u69C7', L'\u69D9'}, // 槇 -> 槙
    {L'\u69D8', L'\u6837'}, // 様 -> 样
    {L'\u6A29', L'\u6743'}, // 権 -> 权
    {L'\u6B05', L'\u6989'}, // 欅 -> 榉
    {L'\u6B53', L'\u6B22'}, // 歓 -> 欢
    {L'\u6B69', L'\u6B65'}, // 歩 -> 步
    {L'\u6B6F', L'\u9F7F'}, // 歯 -> 齿
    {L'\u6B73', L'\u5C81'}, // 歳 -> 岁
    {L'\u6B74', L'\u5386'}, // 歴 -> 历
    {L'\u6BBB', L'\u58F3'}, // 殻 -> 壳
    {L'\u6BCE', L'\u6BCF'}, // 毎 -> 每
    {L'\u6C17', L'\u6C14'}, // 気 -> 气
    {L'\u6C37', L'\u51B0'}, // 氷 -> 冰
    {L'\u6CA2', L'\u6CFD'}, // 沢 -> 泽
    {L'\u6D44', L'\u51C0'}, // 浄 -> 净
    {L'\u6D5C', L'\u6EE8'}, // 浜 -> 滨
    {L'\u6D99', L'\u6CEA'}, // 涙 -> 泪
    {L'\u6E08', L'\u6D4E'}, // 済 -> 济
    {L'\u6E09', L'\u6D89'}, // 渉 -> 涉
    {L'\u6E0B', L'\u6DA9'}, // 渋 -> 涩
    {L'\u6E13', L'\u6EAA'}, // 渓 -> 溪
    {L'\u6E15', L'\u6E0A'}, // 渕 -> 渊
    {L'\u6E80', L'\u6EE1'}, // 満 -> 满
    {L'\u6EDD', L'\u6CF7'}, // 滝 -> 泷
    {L'\u702C', L'\u6FD1'}, // 瀬 -> 濑
    {L'\u7114', L'\u7130'}, // 焔 -> 焰
    {L'\u713C', L'\u70E7'}, // 焼 -> 烧
    {L'\u72A0', L'\u727A'}, // 犠 -> 牺
    {L'\u731F', L'\u730E'}, // 猟 -> 猎
    {L'\u7363', L'\u517D'}, // 獣 -> 兽
    {L'\u7523', L'\u4EA7'}, // 産 -> 产
    {L'\u7573', L'\u53E0'}, // 畳 -> 叠
    {L'\u758E', L'\u758F'}, // 疎 -> 疏
    {L'\u75E9', L'\u7626'}, // 痩 -> 瘦
    {L'\u767A', L'\u53D1'}, // 発 -> 发
    {L'\u770C', L'\u53BF'}, // 県 -> 县
    {L'\u771E', L'\u771F'}, // 眞 -> 真
    {L'\u7815', L'\u788E'}, // 砕 -> 碎
    {L'\u7A32', L'\u7A3B'}, // 稲 -> 稻
    {L'\u7A42', L'\u7A57'}, // 穂 -> 穗
    {L'\u7A4F', L'\u7A33'}, // 穏 -> 稳
    {L'\u7A93', L'\u7A97'}, // 窓 -> 窗
    {L'\u7ADC', L'\u9F99'}, // 竜 -> 龙
    {L'\u7C8B', L'\u7CB9'}, // 粋 -> 粹
    {L'\u7C9B', L'\u8083'}, // 粛 -> 肃
    {L'\u7CF8', L'\u4E1D'}, // 糸 -> 丝
    {L'\u7D4C', L'\u7ECF'}, // 経 -> 经
    {L'\u7D75', L'\u7ED8'}, // 絵 -> 绘
    {L'\u7D76', L'\u7EDD'}, // 絶 -> 绝
    {L'\u7D99', L'\u7EE7'}, // 継 -> 继
    {L'\u7D9A', L'\u7EED'}, // 続 -> 续
    {L'\u7DCF', L'\u603B'}, // 総 -> 总
    {L'\u7DD1', L'\u7EFF'}, // 緑 -> 绿
    {L'\u7E01', L'\u7F18'}, // 縁 -> 缘
    {L'\u7E04', L'\u7EF3'}, // 縄 -> 绳
    {L'\u7E26', L'\u7EB5'}, // 縦 -> 纵
    {L'\u7E4A', L'\u7EA4'}, // 繊 -> 纤
    {L'\u8074', L'\u542C'}, // 聴 -> 听
    {L'\u8133', L'\u8111'}, // 脳 -> 脑
    {L'\u81D3', L'\u810F'}, // 臓 -> 脏
    {L'\u8217', L'\u94FA'}, // 舗 -> 铺
    {L'\u82B8', L'\u827A'}, // 芸 -> 艺
    {L'\u8358', L'\u5E84'}, // 荘 -> 庄
    {L'\u8535', L'\u85CF'}, // 蔵 -> 藏
    {L'\u85AB', L'\u85B0'}, // 薫 -> 薰
    {L'\u85AC', L'\u836F'}, // 薬 -> 药
    {L'\u86CD', L'\u8424'}, // 蛍 -> 萤
    {L'\u874B', L'\u8721'}, // 蝋 -> 蜡
    {L'\u899A', L'\u89C9'}, // 覚 -> 觉
    {L'\u89A7', L'\u89C8'}, // 覧 -> 览
    {L'\u89B3', L'\u89C2'}, // 観 -> 观
    {L'\u8A33', L'\u8BD1'}, // 訳 -> 译
    {L'\u8AAC', L'\u8BF4'}, // 説 -> 说
    {L'\u8AAD', L'\u8BFB'}, // 読 -> 读
    {L'\u8B21', L'\u8C23'}, // 謡 -> 谣
    {L'\u8B72', L'\u8BA9'}, // 譲 -> 让
    {L'\u8B83', L'\u8D5E'}, // 讃 -> 赞
    {L'\u8C4A', L'\u4E30'}, // 豊 -> 丰
    {L'\u8CDB', L'\u8D5E'}, // 賛 -> 赞
    {L'\u8EE2', L'\u8F6C'}, // 転 -> 转
    {L'\u8EFD', L'\u8F7B'}, // 軽 -> 轻
    {L'\u8FBA', L'\u8FB9'}, // 辺 -> 边
    {L'\u9013', L'\u9012'}, // 逓 -> 递
    {L'\u9045', L'\u8FDF'}, // 遅 -> 迟
    {L'\u9089', L'\u8FB9'}, // 邉 -> 边
    {L'\u90F7', L'\u4E61'}, // 郷 -> 乡
    {L'\u9154', L'\u9189'}, // 酔 -> 醉
    {L'\u91B8', L'\u917F'}, // 醸 -> 酿
    {L'\u9244', L'\u94C1'}, // 鉄 -> 铁
    {L'\u92AD', L'\u94B1'}, // 銭 -> 钱
    {L'\u92ED', L'\u9510'}, // 鋭 -> 锐
    {L'\u92F3', L'\u94F8'}, // 鋳 -> 铸
    {L'\u932C', L'\u70BC'}, // 錬 -> 炼
    {L'\u9332', L'\u5F55'}, // 録 -> 录
    {L'\u95A2', L'\u5173'}, // 関 -> 关
    {L'\u95B2', L'\u9605'}, // 閲 -> 阅
    {L'\u95D8', L'\u6597'}, // 闘 -> 斗
    {L'\u967A', L'\u9669'}, // 険 -> 险
    {L'\u96A0', L'\u9690'}, // 隠 -> 隐
    {L'\u96B7', L'\u96B6'}, // 隷 -> 隶
    {L'\u96D1', L'\u6742'}, // 雑 -> 杂
    {L'\u970A', L'\u7075'}, // 霊 -> 灵
    {L'\u983C', L'\u8D56'}, // 頼 -> 赖
    {L'\u9854', L'\u989C'}, // 顔 -> 颜
    {L'\u9855', L'\u663E'}, // 顕 -> 显
    {L'\u99C5', L'\u9A7F'}, // 駅 -> 驿
    {L'\u99C6', L'\u9A71'}, // 駆 -> 驱
    {L'\u9A12', L'\u9A9A'}, // 騒 -> 骚
    {L'\u9A13', L'\u9A8C'}, // 験 -> 验
    {L'\u9AC4', L'\u9AD3'}, // 髄 -> 髓
    {L'\u9AD9', L'\u9AD8'}, // 髙 -> 高
    {L'\u9AEA', L'\u53D1'}, // 髪 -> 发
    {L'\u9B2A', L'\u6597'}, // 鬪 -> 斗
    {L'\u9D0E', L'\u9E25'}, // 鴎 -> 鸥
    {L'\u9D8F', L'\u9E21'}, // 鶏 -> 鸡
    {L'\u9DC4', L'\u9E21'}, // 鷄 -> 鸡
    {L'\u9EBA', L'\u9762'}, // 麺 -> 面
    {L'\u9ED2', L'\u9ED1'}, // 黒 -> 黑
    {L'\u9ED9', L'\u9ED8'}, // 黙 -> 默
    {L'\u9F62', L'\u9F84'}, // 齢 -> 龄
    {L'\uFA10', L'\u51A2'}, // 塚 -> 冢
    {L'\uFA11', L'\u5D0E'}, // 﨑 -> 崎
};

inline wchar_t MapJapaneseKanji(wchar_t ch) noexcept {
    const auto* begin = std::begin(kJapaneseKanjiToSimplified);
    const auto* end = std::end(kJapaneseKanjiToSimplified);
    const auto* it = std::lower_bound(begin, end, ch, [](const KanjiPair& p, wchar_t c) {
        return p.src < c;
    });
    return (it != end && it->src == ch) ? it->dst : ch;
}

inline std::wstring NormalizeJapaneseKanji(std::wstring_view input) {
    std::wstring out;
    out.reserve(input.size());
    for (wchar_t ch : input) out.push_back(MapJapaneseKanji(ch));
    return out;
}

} // namespace ambs::detail
