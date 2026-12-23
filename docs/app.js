const REPO = "2080Tismqz/FlatFLAC";

const I18N = {
  en: {
    title: "Open ABX Listening Test",
    hero_h1: "Can you tell FlatFLAC apart from lossless FLAC?",
    hero_p: "All clips below are open EBU SQAM recordings decoded natively in your browser as standard FLAC. A and B are randomly assigned (one is original lossless, one is FlatFLAC). Every trial picks a fresh hidden X. Switch seamlessly between A, B, and X with zero click — then tell us if you can identify X and which you prefer.",
    hero_notice: "Tip: Use headphones in a quiet room. Discrimination (\"Which is X?\") and Preference (\"Which sounds better?\") are recorded separately.",
    step1: "1. Choose an Open Test Clip (EBU SQAM)",
    step2: "2. Session Setup",
    trials_label: "Trials per clip",
    gear_label: "Model (optional, e.g. HD600 + Apple dongle)",
    device_label: "Playback device type (required)",
    dev_placeholder: "— Select device type —",
    dev_over_ear: "Wired over-ear / on-ear headphones",
    dev_iem: "Wired in-ear monitors (IEM / earbuds)",
    dev_bluetooth: "Bluetooth / wireless headphones",
    dev_speakers: "Speakers / monitors / soundbar",
    dev_builtin: "Built-in laptop / phone speakers",
    dev_other: "Other (please specify)",
    dev_other_ph: "Describe your device, e.g. bone-conduction, car audio",
    dev_required: "Please select your playback device type before starting.",
    dev_other_required: "You chose \"Other\" — please describe your device.",
    comm_dev: "Devices",
    listener_label: "Nickname (optional, public if submitted)",
    start_btn: "Load & Start Blind ABX",
    vol_label: "Volume",
    play_btn: "▶ Play / Pause (Space)",
    loop_label: "Loop clip",
    shortcuts: "Shortcuts: Space = Play/Pause · 1/2/3 = A/B/X",
    q_x: "Trial Answer: Which one is X?",
    q_pref: "Before revealing the answer: Which sounded better / cleaner to you?",
    pref_a: "Prefer A",
    pref_none: "No Preference / Identical",
    pref_b: "Prefer B",
    res_title: "Session Results (Revealed)",
    submit_gh: "Submit Result via GitHub Issue",
    dl_json: "Download JSON",
    try_another: "Test Another Clip",
    submit_note: "Submitting opens a pre-filled GitHub Issue on 2080Tismqz/FlatFLAC. A GitHub Action automatically validates and merges results into the community stats below.",
    comm_title: "Community ABX Results (Collected via GitHub Issues)",
    loading: "Decoding lossless & FlatFLAC streams in Web Audio API...",
    trial_of: (i, n) => `Trial ${i} of ${n} — listen to A, B, and X freely, then answer below.`,
    next_toast: (done, n) => `✔ Answer ${done}/${n} recorded — NEW trial ${done + 1} of ${n} started (X is re-drawn, selector reset to A)`,
    last_toast: "✔ All trials answered — one last question below",
    shortcuts2: "Answer: 4 = X is A · 5 = X is B",
    stat_score: "Correct X",
    stat_p: "Binomial p-value",
    stat_pref: "Preference",
    stat_save: "Size Saved",
    no_comm: "No community submissions yet — be the first to submit a blind test!",
    comm_meta: (n, t) => `Validated sessions: <strong>${n}</strong> · Updated ${t}`,
    th_clip: "Clip",
    th_n: "N",
    th_acc: "Correct",
    th_p: "p-val",
    th_pref: "Pref (Ref/Tie/Flat)",
  },
  zh: {
    title: "公开集 ABX 盲听测试",
    hero_h1: "你能听出 FlatFLAC 和原版无损 FLAC 的区别吗？",
    hero_p: "以下全部素材均来自公开 EBU SQAM 测试集，浏览器直接原生解码标准 FLAC。每轮随机分配 A/B（一个为原版无损，一个为 FlatFLAC），每次试次独立随机抽取隐藏的 X。支持零爆音无缝切轨，且严格分开记录「辨别率」与「偏好」。",
    hero_notice: "提示：建议在安静环境下佩戴耳机。我们严格区分「能否分辨（X 是谁）」与「更喜欢哪一个」。",
    step1: "1. 选择公开测试音频（EBU SQAM）",
    step2: "2. 测试设置",
    trials_label: "试次数量",
    gear_label: "具体型号（选填，如 HD600 + 苹果小尾巴）",
    device_label: "播放设备类型（必填）",
    dev_placeholder: "— 请选择设备类型 —",
    dev_over_ear: "有线头戴式 / 耳罩式耳机",
    dev_iem: "有线入耳式耳机（IEM / 耳塞）",
    dev_bluetooth: "蓝牙 / 无线耳机",
    dev_speakers: "音箱 / 监听音箱 / 回声壁",
    dev_builtin: "笔记本 / 手机内置扬声器",
    dev_other: "其他（请填写）",
    dev_other_ph: "请描述你的设备，如骨传导、车载音响",
    dev_required: "开始前请先选择播放设备类型。",
    dev_other_required: "你选择了“其他”——请填写具体设备。",
    comm_dev: "设备分布",
    listener_label: "昵称（选填，提交后会公开）",
    start_btn: "加载音频并开始盲测",
    vol_label: "音量",
    play_btn: "▶ 播放 / 暂停 (空格)",
    loop_label: "循环播放",
    shortcuts: "快捷键：空格 = 播放/暂停 · 1 / 2 / 3 = 切换 A / B / X",
    q_x: "本轮判断：X 是哪一个？",
    q_pref: "揭晓答案前：你觉得 A 和 B 哪个听起来更好/更自然？",
    pref_a: "偏好 A",
    pref_none: "无偏好 / 听不出区别",
    pref_b: "偏好 B",
    res_title: "本轮盲测结果（已揭晓）",
    submit_gh: "通过 GitHub Issue 提交结果",
    dl_json: "下载本地 JSON",
    try_another: "换一首继续测",
    submit_note: "点击提交会打开预填好的 GitHub Issue 页面（2080Tismqz/FlatFLAC），提交后由 GitHub Actions 自动校验并汇总进下方社区统计表。",
    comm_title: "社区公开 ABX 统计（由 GitHub Issues 自动收集）",
    loading: "正在用浏览器原生 Web Audio API 解码两份标准 FLAC...",
    trial_of: (i, n) => `第 ${i} / ${n} 轮 —— 自由切换对比 A、B、X 后在下方作答`,
    next_toast: (done, n) => `✔ 已记录第 ${done}/${n} 轮 —— 已进入第 ${done + 1} 轮（X 已重新随机，选择已复位到 A）`,
    last_toast: "✔ 全部试次已作答 —— 还剩最后一个偏好问题",
    shortcuts2: "作答：4 = X 是 A · 5 = X 是 B",
    stat_score: "X 辨别正确",
    stat_p: "二项检验 p 值",
    stat_pref: "听感偏好",
    stat_save: "体积节省",
    no_comm: "暂时还没有社区记录——欢迎提交第一份盲听结果！",
    comm_meta: (n, t) => `已验证记录：<strong>${n}</strong> 份 · 更新于 ${t}`,
    th_clip: "曲目",
    th_n: "次",
    th_acc: "正确率",
    th_p: "p 值",
    th_pref: "偏好(原/无/Flat)",
  },
  ja: {
    title: "オープン ABX ブラインドテスト",
    hero_h1: "FlatFLAC と無損失 FLAC を聴き分けられますか？",
    hero_p: "すべての音源は公開 EBU SQAM テスト素材で、ブラウザの標準 FLAC デコーダで直接再生されます。A と B はランダムに割り当てられ（片方が無損失原音、片方が FlatFLAC）、試行ごとに新しい X が選ばれます。クリック音なしで瞬時に切り替え可能です。",
    hero_notice: "ヒント：静かな環境でヘッドホンの使用をおすすめします。識別率（X の正答率）と好みは分けて記録されます。",
    step1: "1. 公開テスト音源を選択 (EBU SQAM)",
    step2: "2. セッション設定",
    trials_label: "試行回数",
    gear_label: "型番（任意、例：HD600 + Apple ドングル）",
    device_label: "再生デバイス種別（必須）",
    dev_placeholder: "— デバイス種別を選択 —",
    dev_over_ear: "有線オーバーイヤー / オンイヤーヘッドホン",
    dev_iem: "有線インイヤー（IEM / イヤホン）",
    dev_bluetooth: "Bluetooth / ワイヤレスヘッドホン",
    dev_speakers: "スピーカー / モニター / サウンドバー",
    dev_builtin: "PC / スマホ内蔵スピーカー",
    dev_other: "その他（具体的に入力）",
    dev_other_ph: "デバイスを記述（例：骨伝導、車載オーディオ）",
    dev_required: "開始前に再生デバイス種別を選択してください。",
    dev_other_required: "「その他」を選択しました — デバイスを入力してください。",
    comm_dev: "デバイス分布",
    listener_label: "ニックネーム（任意・公開）",
    start_btn: "読み込んでブラインドテスト開始",
    vol_label: "音量",
    play_btn: "▶ 再生 / 一時停止 (Space)",
    loop_label: "ループ再生",
    shortcuts: "ショートカット：Space = 再生/停止 · 1/2/3 = A/B/X",
    q_x: "回答：X はどちらですか？",
    q_pref: "結果を見る前に：A と B のどちらが好ましいと感じましたか？",
    pref_a: "A が好み",
    pref_none: "差なし / 好みなし",
    pref_b: "B が好み",
    res_title: "テスト結果（公開）",
    submit_gh: "GitHub Issue で結果を送信",
    dl_json: "JSON をダウンロード",
    try_another: "別の音源を試す",
    submit_note: "送信すると 2080Tismqz/FlatFLAC の入力済み Issue 画面が開き、GitHub Actions が自動でコミュニティ統計へ集計します。",
    comm_title: "コミュニティ ABX 統計（GitHub Issues 自動集計）",
    loading: "Web Audio API で標準 FLAC をデコード中...",
    trial_of: (i, n) => `試行 ${i} / ${n} — A・B・X を自由に切り替えて回答してください`,
    next_toast: (done, n) => `✔ ${done}/${n} 回目を記録 — 試行 ${done + 1} を開始（X は再抽選、選択は A にリセット）`,
    last_toast: "✔ 全試行の回答完了 — 最後に好みを選んでください",
    shortcuts2: "回答：4 = X は A · 5 = X は B",
    stat_score: "X 正答数",
    stat_p: "二項検定 p 値",
    stat_pref: "好み",
    stat_save: "容量削減",
    no_comm: "まだ投稿がありません。最初のテスト結果をぜひ送信してください！",
    comm_meta: (n, t) => `検証済み：<strong>${n}</strong> 件 · 更新 ${t}`,
    th_clip: "音源",
    th_n: "件",
    th_acc: "正答率",
    th_p: "p 値",
    th_pref: "好み(原/無/Flat)",
  },
};


// Two-level device picker: category -> specific type (+ optional model free text)
const DEV_CATS = {
  headphone: ["over_ear", "iem", "bt_over", "tws", "bone", "other"],
  speaker: ["desktop", "monitor", "soundbar", "hifi", "other"],
  builtin: ["laptop", "phone", "other"],
  other: [],
};
const DEV_I18N = {
  en: {
    ph_cat: "\u2014 1) Select device category \u2014",
    ph_type: "\u2014 2) Select specific type \u2014",
    cat: { headphone: "Headphones / earphones", speaker: "Speakers", builtin: "Built-in laptop / phone / tablet speakers", other: "Other (please specify)" },
    type: {
      headphone_over_ear: "Wired over-ear / on-ear", headphone_iem: "Wired in-ear (IEM / earbuds)", headphone_bt_over: "Bluetooth over-ear / on-ear",
      headphone_tws: "True-wireless earbuds (TWS)", headphone_bone: "Bone-conduction / open-ear", headphone_other: "Other headphones (please specify)",
      speaker_desktop: "Desktop / PC speakers", speaker_monitor: "Studio monitors", speaker_soundbar: "Soundbar / TV / Bluetooth speaker",
      speaker_hifi: "Hi-Fi bookshelf / floor-standing", speaker_other: "Other speakers (please specify)",
      builtin_laptop: "Laptop built-in", builtin_phone: "Phone / tablet built-in", builtin_other: "Other built-in (please specify)",
      other: "Other (please specify)",
    },
    other_ph: "Describe your device (required)",
    gear_ph: "e.g. HD600 + Apple dongle (optional)",
    listener_ph: "anonymous",
    t8: "8 (quick)", t10: "10 (recommended)", t12: "12 (strict)", t16: "16 (audiophile)",
  },
  zh: {
    ph_cat: "\u2014 \u7b2c\u4e00\u6b65\uff1a\u9009\u62e9\u8bbe\u5907\u5927\u7c7b \u2014",
    ph_type: "\u2014 \u7b2c\u4e8c\u6b65\uff1a\u9009\u62e9\u5177\u4f53\u7c7b\u578b \u2014",
    cat: { headphone: "\u8033\u673a", speaker: "\u97f3\u7bb1", builtin: "\u7b14\u8bb0\u672c / \u624b\u673a / \u5e73\u677f\u5185\u7f6e\u626c\u58f0\u5668", other: "\u5176\u4ed6\uff08\u8bf7\u586b\u5199\uff09" },
    type: {
      headphone_over_ear: "\u6709\u7ebf\u5934\u6234\u5f0f / \u8033\u7f69\u5f0f", headphone_iem: "\u6709\u7ebf\u5165\u8033\u5f0f\uff08IEM / \u8033\u585e\uff09", headphone_bt_over: "\u84dd\u7259\u5934\u6234\u5f0f",
      headphone_tws: "\u771f\u65e0\u7ebf\u8033\u673a\uff08TWS\uff09", headphone_bone: "\u9aa8\u4f20\u5bfc / \u5f00\u653e\u5f0f\u4f69\u6234", headphone_other: "\u5176\u4ed6\u8033\u673a\uff08\u8bf7\u586b\u5199\uff09",
      speaker_desktop: "\u684c\u9762 / \u7535\u8111\u97f3\u7bb1", speaker_monitor: "\u76d1\u542c\u97f3\u7bb1", speaker_soundbar: "\u56de\u58f0\u58c1 / \u7535\u89c6 / \u84dd\u7259\u97f3\u7bb1",
      speaker_hifi: "Hi-Fi \u4e66\u67b6\u7bb1 / \u843d\u5730\u7bb1", speaker_other: "\u5176\u4ed6\u97f3\u7bb1\uff08\u8bf7\u586b\u5199\uff09",
      builtin_laptop: "\u7b14\u8bb0\u672c\u5185\u7f6e", builtin_phone: "\u624b\u673a / \u5e73\u677f\u5185\u7f6e", builtin_other: "\u5176\u4ed6\u5185\u7f6e\uff08\u8bf7\u586b\u5199\uff09",
      other: "\u5176\u4ed6\uff08\u8bf7\u586b\u5199\uff09",
    },
    other_ph: "\u8bf7\u63cf\u8ff0\u4f60\u7684\u8bbe\u5907\uff08\u5fc5\u586b\uff09",
    gear_ph: "\u578b\u53f7\uff0c\u5982 HD600 + \u82f9\u679c\u5c0f\u5c3e\u5df4\uff08\u9009\u586b\uff09",
    listener_ph: "\u533f\u540d",
    t8: "8\uff08\u5feb\u901f\uff09", t10: "10\uff08\u63a8\u8350\uff09", t12: "12\uff08\u4e25\u683c\uff09", t16: "16\uff08\u53d1\u70e7\u53cb\uff09",
  },
  ja: {
    ph_cat: "\u2014 \u2460 \u30c7\u30d0\u30a4\u30b9\u306e\u5927\u5206\u985e\u3092\u9078\u629e \u2014",
    ph_type: "\u2014 \u2461 \u5177\u4f53\u7684\u306a\u7a2e\u985e\u3092\u9078\u629e \u2014",
    cat: { headphone: "\u30d8\u30c3\u30c9\u30db\u30f3 / \u30a4\u30e4\u30db\u30f3", speaker: "\u30b9\u30d4\u30fc\u30ab\u30fc", builtin: "PC / \u30b9\u30de\u30db / \u30bf\u30d6\u30ec\u30c3\u30c8\u5185\u8535\u30b9\u30d4\u30fc\u30ab\u30fc", other: "\u305d\u306e\u4ed6\uff08\u5165\u529b\uff09" },
    type: {
      headphone_over_ear: "\u6709\u7dda\u30aa\u30fc\u30d0\u30fc\u30a4\u30e4\u30fc / \u30aa\u30f3\u30a4\u30e4\u30fc", headphone_iem: "\u6709\u7dda\u30a4\u30f3\u30a4\u30e4\u30fc\uff08IEM / \u30a4\u30e4\u30db\u30f3\uff09", headphone_bt_over: "Bluetooth \u30aa\u30fc\u30d0\u30fc\u30a4\u30e4\u30fc",
      headphone_tws: "\u5b8c\u5168\u30ef\u30a4\u30e4\u30ec\u30b9\u30a4\u30e4\u30db\u30f3\uff08TWS\uff09", headphone_bone: "\u9aa8\u4f1d\u5c0e / \u30aa\u30fc\u30d7\u30f3\u30a4\u30e4\u30fc", headphone_other: "\u305d\u306e\u4ed6\u30d8\u30c3\u30c9\u30db\u30f3\uff08\u5165\u529b\uff09",
      speaker_desktop: "\u30c7\u30b9\u30af\u30c8\u30c3\u30d7 / PC \u30b9\u30d4\u30fc\u30ab\u30fc", speaker_monitor: "\u30b9\u30bf\u30b8\u30aa\u30e2\u30cb\u30bf\u30fc", speaker_soundbar: "\u30b5\u30a6\u30f3\u30c9\u30d0\u30fc / TV / Bluetooth \u30b9\u30d4\u30fc\u30ab\u30fc",
      speaker_hifi: "Hi-Fi \u30d6\u30c3\u30af\u30b7\u30a7\u30eb\u30d5 / \u30d5\u30ed\u30a2\u30b9\u30bf\u30f3\u30c9", speaker_other: "\u305d\u306e\u4ed6\u30b9\u30d4\u30fc\u30ab\u30fc\uff08\u5165\u529b\uff09",
      builtin_laptop: "\u30ce\u30fc\u30c8 PC \u5185\u8535", builtin_phone: "\u30b9\u30de\u30db / \u30bf\u30d6\u30ec\u30c3\u30c8\u5185\u8535", builtin_other: "\u305d\u306e\u4ed6\u5185\u8535\uff08\u5165\u529b\uff09",
      other: "\u305d\u306e\u4ed6\uff08\u5165\u529b\uff09",
    },
    other_ph: "\u30c7\u30d0\u30a4\u30b9\u3092\u8a18\u8ff0\uff08\u5fc5\u9808\uff09",
    gear_ph: "\u578b\u756a\u3001\u4f8b\uff1aHD600 + Apple \u30c9\u30f3\u30b0\u30eb\uff08\u4efb\u610f\uff09",
    listener_ph: "\u533f\u540d",
    t8: "8\uff08\u30af\u30a4\u30c3\u30af\uff09", t10: "10\uff08\u304a\u3059\u3059\u3081\uff09", t12: "12\uff08\u53b3\u5bc6\uff09", t16: "16\uff08\u30aa\u30fc\u30c7\u30a3\u30aa\u30d5\u30a1\u30a4\u30eb\uff09",
  },
};
for (const l of Object.keys(DEV_I18N)) {
  const d = DEV_I18N[l];
  I18N[l].other_ph_dev = d.other_ph;
  Object.assign(I18N[l], { dev_other_ph: d.other_ph, gear_ph: d.gear_ph, listener_ph: d.listener_ph, t8: d.t8, t10: d.t10, t12: d.t12, t16: d.t16 });
}
function devLabel(key) {
  const d = DEV_I18N[lang];
  if (key === "legacy") return "?";
  if (d.type[key]) return d.type[key];
  return key;
}
function renderDevicePicker() {
  const d = DEV_I18N[lang];
  const catSel = document.getElementById("device-cat");
  const typeSel = document.getElementById("device-type");
  const prevCat = catSel.value;
  const prevType = typeSel.value;
  catSel.innerHTML = `<option value="">${d.ph_cat}</option>` + Object.keys(DEV_CATS).map((c) => `<option value="${c}">${d.cat[c]}</option>`).join("");
  catSel.value = prevCat;
  fillTypeOptions(prevType);
}
function fillTypeOptions(preselect = "") {
  const d = DEV_I18N[lang];
  const cat = document.getElementById("device-cat").value;
  const typeSel = document.getElementById("device-type");
  const other = document.getElementById("device-other");
  if (!cat || cat === "other") {
    typeSel.classList.add("hidden");
    typeSel.innerHTML = "";
  } else {
    typeSel.classList.remove("hidden");
    typeSel.innerHTML = `<option value="">${d.ph_type}</option>` + DEV_CATS[cat].map((t) => `<option value="${cat}_${t}">${d.type[cat + "_" + t]}</option>`).join("");
    typeSel.value = preselect;
  }
  const key = currentDeviceKey();
  other.classList.toggle("hidden", !(key && key.endsWith("other")));
}
function currentDeviceKey() {
  const cat = document.getElementById("device-cat").value;
  if (!cat) return "";
  if (cat === "other") return "other";
  return document.getElementById("device-type").value;
}

const RESULT_I18N = {
  en: { none: "No Preference", ref: "Original Lossless", reveal: "Blind Mapping Revealed:", orig_flac: "Original Lossless FLAC", specs: "Objective Clip Specs:", specs_body: (a, b, snr) => `Lossless ${a} kbps vs FlatFLAC ${b} kbps (Full-band SNR ${snr} dB).` },
  zh: { none: "\u65e0\u504f\u597d", ref: "\u539f\u7248\u65e0\u635f", reveal: "\u76f2\u6d4b\u6620\u5c04\u5df2\u63ed\u6653\uff1a", orig_flac: "\u539f\u7248\u65e0\u635f FLAC", specs: "\u5ba2\u89c2\u53c2\u6570\uff1a", specs_body: (a, b, snr) => `\u65e0\u635f ${a} kbps vs FlatFLAC ${b} kbps\uff08\u5168\u9891 SNR ${snr} dB\uff09\u3002` },
  ja: { none: "\u597d\u307f\u306a\u3057", ref: "\u539f\u97f3\uff08\u7121\u640d\u5931\uff09", reveal: "\u30d6\u30e9\u30a4\u30f3\u30c9\u5272\u5f53\u3066\u306e\u516c\u958b\uff1a", orig_flac: "\u539f\u97f3\u7121\u640d\u5931 FLAC", specs: "\u5ba2\u89b3\u30b9\u30da\u30c3\u30af\uff1a", specs_body: (a, b, snr) => `\u7121\u640d\u5931 ${a} kbps vs FlatFLAC ${b} kbps\uff08\u5168\u5e2f\u57df SNR ${snr} dB\uff09\u3002` },
};

let lang = "en";
let clips = [];
let selectedClip = null;
let audioCtx = null;
let buffers = { A: null, B: null };
let mapping = { A: "ref", B: "flatflac" }; // blind randomized per session
let session = null;

// Synchronized playback state
let playing = false;
let activeSlot = "A"; // 'A', 'B', or 'X'
let sources = { A: null, B: null };
let gains = { A: null, B: null };
let masterGain = null;
let startCtxTime = 0;
let offsetSec = 0;
let rafId = null;

function applyLang(l) {
  lang = l;
  document.querySelectorAll(".lang-switch button").forEach((b) => b.classList.toggle("active", b.dataset.lang === l));
  document.querySelectorAll("[data-i18n]").forEach((el) => {
    const key = el.dataset.i18n;
    if (I18N[l][key]) el.textContent = I18N[l][key];
  });
  document.querySelectorAll("[data-i18n-ph]").forEach((el) => {
    if (I18N[l][el.dataset.i18nPh]) el.placeholder = I18N[l][el.dataset.i18nPh];
  });
  renderDevicePicker();
  renderClips();
  renderCommunity();
  if (session && !session.done) updateStageHeader();
}

function renderClips() {
  const list = document.getElementById("clip-list");
  list.innerHTML = "";
  clips.forEach((c) => {
    const div = document.createElement("div");
    div.className = "clip-item" + (selectedClip && selectedClip.id === c.id ? " selected" : "");
    div.innerHTML = `
      <div>
        <div><strong>${c.title[lang] || c.title.en}</strong></div>
        <div class="clip-meta">${c.desc[lang] || c.desc.en} · ${c.sr / 1000} kHz / ${c.bits}-bit · ${c.duration_s}s</div>
      </div>
      <span class="clip-pill">-${c.saving_pct}%</span>
    `;
    div.onclick = () => {
      selectedClip = c;
      document.getElementById("start-btn").disabled = false;
      renderClips();
    };
    list.appendChild(div);
  });
}

function binomPValue(k, n) {
  // One-sided upper tail P(Bin(n, 0.5) >= k)
  let sum = 0;
  let comb = 1;
  for (let i = 0; i <= n; i++) {
    if (i > 0) comb = (comb * (n - i + 1)) / i;
    if (i >= k) sum += comb;
  }
  return sum / Math.pow(2, n);
}

function stopAudio(resetOffset = false) {
  if (rafId) cancelAnimationFrame(rafId);
  rafId = null;
  if (playing && audioCtx) {
    const dur = buffers.A.duration;
    const elapsed = audioCtx.currentTime - startCtxTime;
    offsetSec = document.getElementById("loop-toggle").checked ? (offsetSec + elapsed) % dur : Math.min(dur, offsetSec + elapsed);
  }
  ["A", "B"].forEach((k) => {
    if (sources[k]) {
      try { sources[k].stop(); } catch (_) {}
      sources[k].disconnect();
      sources[k] = null;
    }
  });
  playing = false;
  if (resetOffset) {
    offsetSec = 0;
    document.getElementById("seek-bar").value = 0;
    document.getElementById("time-cur").textContent = "0.0s";
  }
}

function applySlotGains() {
  if (!audioCtx || !gains.A || !gains.B) return;
  const target = activeSlot === "X" ? session.trials[session.idx].xSlot : activeSlot;
  const now = audioCtx.currentTime;
  const fade = 0.006; // 6ms click-free micro-crossfade
  gains.A.gain.cancelScheduledValues(now);
  gains.B.gain.cancelScheduledValues(now);
  gains.A.gain.setTargetAtTime(target === "A" ? 1.0 : 0.0, now, fade / 3);
  gains.B.gain.setTargetAtTime(target === "B" ? 1.0 : 0.0, now, fade / 3);
  document.querySelectorAll(".abx-btn").forEach((b) => b.classList.toggle("active", b.dataset.src === activeSlot));
}

function startPlayback(fromSec = offsetSec) {
  if (!audioCtx || !buffers.A) return;
  stopAudio(false);
  if (audioCtx.state === "suspended") audioCtx.resume();
  const dur = buffers.A.duration;
  const loop = document.getElementById("loop-toggle").checked;
  offsetSec = Math.max(0, Math.min(dur - 0.02, fromSec));

  masterGain = audioCtx.createGain();
  masterGain.gain.value = parseFloat(document.getElementById("volume-slider").value);
  masterGain.connect(audioCtx.destination);

  ["A", "B"].forEach((k) => {
    const src = audioCtx.createBufferSource();
    src.buffer = buffers[k];
    src.loop = loop;
    const g = audioCtx.createGain();
    g.gain.value = 0;
    src.connect(g);
    g.connect(masterGain);
    sources[k] = src;
    gains[k] = g;
  });

  startCtxTime = audioCtx.currentTime + 0.01;
  sources.A.start(startCtxTime, offsetSec);
  sources.B.start(startCtxTime, offsetSec);
  playing = true;
  applySlotGains();

  const tick = () => {
    if (!playing) return;
    const elapsed = Math.max(0, audioCtx.currentTime - startCtxTime);
    const cur = loop ? (offsetSec + elapsed) % dur : Math.min(dur, offsetSec + elapsed);
    document.getElementById("seek-bar").value = cur.toFixed(2);
    document.getElementById("time-cur").textContent = cur.toFixed(1) + "s";
    if (!loop && cur >= dur - 0.02) {
      stopAudio(true);
      return;
    }
    rafId = requestAnimationFrame(tick);
  };
  rafId = requestAnimationFrame(tick);
}

function updateStageHeader() {
  document.getElementById("stage-clip-title").textContent = selectedClip.title[lang] || selectedClip.title.en;
  document.getElementById("stage-progress").textContent = I18N[lang].trial_of(session.idx + 1, session.n);
  const bar = document.getElementById("trial-dots");
  if (bar) {
    bar.innerHTML = session.trials
      .map((t, i) => `<span class="dot ${i < session.idx ? "done" : i === session.idx ? "cur" : ""}"></span>`)
      .join("");
  }
}

let toastTimer = null;
function showToast(msg) {
  const el = document.getElementById("toast");
  if (!el) return;
  el.textContent = msg;
  el.classList.remove("hidden");
  el.classList.remove("flash");
  void el.offsetWidth;
  el.classList.add("flash");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.add("hidden"), 4500);
}

function resetSelection() {
  // New trial: always return to A so the previous X/B selection never lingers
  activeSlot = "A";
  if (playing) applySlotGains();
  else document.querySelectorAll(".abx-btn").forEach((b) => b.classList.toggle("active", b.dataset.src === "A"));
  document.querySelectorAll(".vote-btn, .pref-btn, .abx-btn").forEach((b) => b.blur());
}

async function beginSession() {
  const status = document.getElementById("load-status");
  const startBtn = document.getElementById("start-btn");
  const devCat = document.getElementById("device-cat");
  const devSel = document.getElementById("device-type");
  const devOther = document.getElementById("device-other");
  [devCat, devSel, devOther].forEach((el) => el.classList.remove("invalid"));
  if (!devCat.value) {
    status.textContent = I18N[lang].dev_required;
    devCat.classList.add("invalid");
    devCat.focus();
    return;
  }
  const deviceType = currentDeviceKey();
  if (!deviceType) {
    status.textContent = I18N[lang].dev_required;
    devSel.classList.add("invalid");
    devSel.focus();
    return;
  }
  if (deviceType.endsWith("other") && !devOther.value.trim()) {
    status.textContent = I18N[lang].dev_other_required;
    devOther.classList.add("invalid");
    devOther.focus();
    return;
  }
  const deviceCategory = devCat.value;
  const deviceOther = deviceType.endsWith("other") ? devOther.value.trim().slice(0, 60) : "";
  startBtn.disabled = true;
  status.textContent = I18N[lang].loading;

  try {
    if (!audioCtx) audioCtx = new (window.AudioContext || window.webkitAudioContext)();
    const [refBuf, encBuf] = await Promise.all([
      fetch(selectedClip.ref_url).then((r) => r.arrayBuffer()).then((ab) => audioCtx.decodeAudioData(ab)),
      fetch(selectedClip.encoded_url).then((r) => r.arrayBuffer()).then((ab) => audioCtx.decodeAudioData(ab)),
    ]);

    // Blind random assignment of A/B
    if (Math.random() < 0.5) {
      mapping = { A: "ref", B: "flatflac" };
      buffers = { A: refBuf, B: encBuf };
    } else {
      mapping = { A: "flatflac", B: "ref" };
      buffers = { A: encBuf, B: refBuf };
    }

    const n = parseInt(document.getElementById("trial-count").value, 10);
    const trials = Array.from({ length: n }, () => ({
      xSlot: Math.random() < 0.5 ? "A" : "B",
      guess: null,
      correct: null,
    }));

    session = {
      session_id: "abx-" + Math.random().toString(36).slice(2, 10),
      timestamp_utc: new Date().toISOString(),
      clip_id: selectedClip.id,
      ref_kbps: selectedClip.ref_kbps,
      encoded_kbps: selectedClip.encoded_kbps,
      saving_pct: selectedClip.saving_pct,
      snr_db: selectedClip.snr_db,
      cli_mode: selectedClip.cli_mode,
      n,
      idx: 0,
      trials,
      preference_slot: null,
      preference_codec: null,
      gear: document.getElementById("gear-input").value.trim().slice(0, 80),
      device_category: deviceCategory,
      device_type: deviceType,
      device_other: deviceOther,
      listener: document.getElementById("listener-input").value.trim().slice(0, 40) || "anonymous",
      done: false,
    };

    const dur = refBuf.duration;
    document.getElementById("seek-bar").max = dur.toFixed(2);
    document.getElementById("time-dur").textContent = dur.toFixed(1) + "s";
    document.getElementById("abx-stage").classList.remove("hidden");
    document.getElementById("result-stage").classList.add("hidden");
    document.getElementById("pref-box").classList.add("hidden");
    document.querySelector(".vote-box").classList.remove("hidden");
    activeSlot = "A";
    offsetSec = 0;
    updateStageHeader();
    startPlayback(0);
    document.getElementById("toast").classList.add("hidden");
    status.textContent = "";
    document.getElementById("abx-stage").scrollIntoView({ behavior: "smooth" });
  } catch (err) {
    status.textContent = (lang === "zh" ? "\u97f3\u9891\u52a0\u8f7d\u5931\u8d25\uff1a" : lang === "ja" ? "\u97f3\u58f0\u8aad\u307f\u8fbc\u307f\u30a8\u30e9\u30fc\uff1a" : "Error loading audio: ") + err.message;
  } finally {
    startBtn.disabled = false;
  }
}

function recordVote(slotGuess) {
  if (!session || session.done) return;
  const tr = session.trials[session.idx];
  tr.guess = slotGuess;
  tr.correct = slotGuess === tr.xSlot;
  session.idx += 1;
  if (session.idx < session.n) {
    updateStageHeader();
    resetSelection();
    showToast(I18N[lang].next_toast(session.idx, session.n));
    document.getElementById("abx-stage").classList.remove("pulse");
    void document.getElementById("abx-stage").offsetWidth;
    document.getElementById("abx-stage").classList.add("pulse");
  } else {
    // Ask preference BEFORE revealing hidden A/B mapping!
    resetSelection();
    updateStageHeader();
    document.querySelector(".vote-box").classList.add("hidden");
    document.getElementById("pref-box").classList.remove("hidden");
    showToast(I18N[lang].last_toast);
    document.getElementById("pref-box").scrollIntoView({ behavior: "smooth", block: "center" });
  }
}

function finishSession(prefSlot) {
  stopAudio(true);
  session.done = true;
  session.preference_slot = prefSlot;
  session.preference_codec = prefSlot === "none" ? "none" : mapping[prefSlot];
  const correct = session.trials.filter((t) => t.correct).length;
  const pVal = binomPValue(correct, session.n);
  session.correct = correct;
  session.accuracy = +(correct / session.n).toFixed(4);
  session.p_value = +pVal.toFixed(5);

  const RL = RESULT_I18N[lang];
  const prefLabel = session.preference_codec === "none" ? RL.none : session.preference_codec === "ref" ? RL.ref : "FlatFLAC";

  document.getElementById("abx-stage").classList.add("hidden");
  document.getElementById("result-stage").classList.remove("hidden");
  document.getElementById("result-summary").innerHTML = `
    <div class="stat-box"><div class="stat-val">${correct} / ${session.n}</div><div class="stat-lbl">${I18N[lang].stat_score} (${(session.accuracy * 100).toFixed(0)}%)</div></div>
    <div class="stat-box"><div class="stat-val">${pVal < 0.001 ? "< 0.001" : pVal.toFixed(3)}</div><div class="stat-lbl">${I18N[lang].stat_p}</div></div>
    <div class="stat-box"><div class="stat-val">${prefLabel}</div><div class="stat-lbl">${I18N[lang].stat_pref}</div></div>
    <div class="stat-box"><div class="stat-val">-${session.saving_pct}%</div><div class="stat-lbl">${I18N[lang].stat_save} (${session.ref_kbps} → ${session.encoded_kbps} kbps)</div></div>
  `;
  document.getElementById("result-reveal").innerHTML = `
    <strong>${RL.reveal}</strong>
    A = <code>${mapping.A === "ref" ? RL.orig_flac : "FlatFLAC (" + session.cli_mode + ")"}</code> ·
    B = <code>${mapping.B === "ref" ? RL.orig_flac : "FlatFLAC (" + session.cli_mode + ")"}</code><br/>
    <strong>${RL.specs}</strong> ${RL.specs_body(session.ref_kbps, session.encoded_kbps, session.snr_db)}
  `;
}

function exportPayload() {
  return {
    schema: "flatflac-abx-v2",
    session_id: session.session_id,
    timestamp_utc: session.timestamp_utc,
    clip_id: session.clip_id,
    cli_mode: session.cli_mode,
    ref_kbps: session.ref_kbps,
    encoded_kbps: session.encoded_kbps,
    snr_db: session.snr_db,
    trials: session.n,
    correct: session.correct,
    p_value: session.p_value,
    preference: session.preference_codec,
    gear: session.gear,
    device_type: session.device_type,
    device_category: session.device_category,
    device_other: session.device_other,
    listener: session.listener,
    trial_outcomes: session.trials.map((t) => (t.correct ? 1 : 0)),
  };
}

function submitToGitHub() {
  const payload = exportPayload();
  const title = `[ABX] ${payload.clip_id} — ${payload.correct}/${payload.trials} (p=${payload.p_value}, pref=${payload.preference})`;
  const body = [
    "### FlatFLAC Community ABX Submission",
    "",
    "Please keep the JSON block below intact and click **Submit new issue**.",
    "",
    "```json",
    JSON.stringify(payload, null, 2),
    "```",
  ].join("\n");
  const url = `https://github.com/${REPO}/issues/new?labels=abx-result&title=${encodeURIComponent(title)}&body=${encodeURIComponent(body)}`;
  window.open(url, "_blank", "noopener");
}

function downloadJson() {
  const payload = exportPayload();
  const blob = new Blob([JSON.stringify(payload, null, 2)], { type: "application/json" });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = `${payload.session_id}_${payload.clip_id}.json`;
  a.click();
}

let communityCache = null;

function renderCommunity() {
  const box = document.getElementById("community-box");
  const data = communityCache;
  if (!data || !data.clips || Object.keys(data.clips).length === 0) {
    box.textContent = I18N[lang].no_comm;
    return;
  }
  const t = I18N[lang];
  const updated = (data.updated_utc || "").replace("T", " ").replace(/:\d\dZ$/, " UTC");
  const titleMap = Object.fromEntries(clips.map((c) => [c.id, c.title[lang] || c.title.en]));
  let html = `<p class="small comm-meta">${t.comm_meta(data.total_sessions, updated)}</p>`;
  html += `<div class="table-wrap"><table class="comm-table"><thead><tr><th>${t.th_clip}</th><th class="num">${t.th_n}</th><th class="num">${t.th_acc}</th><th class="num">${t.th_p}</th><th class="num">${t.th_pref}</th></tr></thead><tbody>`;
  for (const [cid, s] of Object.entries(data.clips)) {
    const p = binomPValue(s.correct, s.trials);
    const pct = Math.round((100 * s.correct) / s.trials);
    const label = titleMap[cid] || cid;
    html += `<tr><td class="clip-col" title="${cid}">${label}</td><td class="num">${s.sessions}</td><td class="num">${s.correct}/${s.trials} (${pct}%)</td><td class="num">${p < 0.001 ? "<0.001" : p.toFixed(3)}</td><td class="num">${s.pref_ref}/${s.pref_none}/${s.pref_flatflac}</td></tr>`;
  }
  html += "</tbody></table></div>";
  const devNames = new Proxy({}, { get: (_, k) => devLabel(k) });
  if (data.devices && Object.keys(data.devices).length) {
    const parts = Object.entries(data.devices).map(([k, v]) => `${devNames[k] || k}: <strong>${v}</strong>`);
    html += `<p class="small comm-meta">${t.comm_dev} — ${parts.join(" · ")}</p>`;
  }
  box.innerHTML = html;
}

async function loadCommunity() {
  try {
    const r = await fetch("community-results.json?t=" + Date.now());
    if (!r.ok) throw new Error("missing");
    communityCache = await r.json();
  } catch (_) {
    communityCache = null;
  }
  renderCommunity();
}

document.addEventListener("DOMContentLoaded", async () => {
  document.querySelectorAll(".lang-switch button").forEach((b) => {
    b.onclick = () => applyLang(b.dataset.lang);
  });
  document.getElementById("start-btn").onclick = beginSession;
  document.getElementById("device-cat").onchange = (e) => {
    e.target.classList.remove("invalid");
    document.getElementById("load-status").textContent = "";
    fillTypeOptions("");
    const ty = document.getElementById("device-type");
    if (!ty.classList.contains("hidden")) ty.focus();
    else if (!document.getElementById("device-other").classList.contains("hidden")) document.getElementById("device-other").focus();
  };
  document.getElementById("device-type").onchange = (e) => {
    e.target.classList.remove("invalid");
    document.getElementById("load-status").textContent = "";
    fillTypeOptions(e.target.value);
    const o = document.getElementById("device-other");
    if (!o.classList.contains("hidden")) o.focus();
  };
  document.getElementById("btn-play").onclick = () => (playing ? stopAudio(false) : startPlayback(offsetSec));
  document.querySelectorAll(".abx-btn").forEach((b) => {
    b.onclick = () => {
      activeSlot = b.dataset.src;
      if (!playing) startPlayback(offsetSec);
      else applySlotGains();
    };
  });
  document.getElementById("volume-slider").oninput = (e) => {
    if (masterGain) masterGain.gain.value = parseFloat(e.target.value);
  };
  document.getElementById("seek-bar").oninput = (e) => {
    offsetSec = parseFloat(e.target.value);
    document.getElementById("time-cur").textContent = offsetSec.toFixed(1) + "s";
    if (playing) startPlayback(offsetSec);
  };
  document.getElementById("vote-xa").onclick = () => recordVote("A");
  document.getElementById("vote-xb").onclick = () => recordVote("B");
  document.querySelectorAll(".pref-btn").forEach((b) => {
    b.onclick = () => finishSession(b.dataset.pref);
  });
  document.getElementById("submit-gh-btn").onclick = submitToGitHub;
  document.getElementById("download-json-btn").onclick = downloadJson;
  document.getElementById("again-btn").onclick = () => {
    stopAudio(true);
    session = null;
    document.getElementById("result-stage").classList.add("hidden");
    document.getElementById("abx-stage").classList.add("hidden");
    window.scrollTo({ top: 0, behavior: "smooth" });
  };
  document.addEventListener("keydown", (e) => {
    if (!session || session.done || ["INPUT", "SELECT", "TEXTAREA"].includes(document.activeElement.tagName)) return;
    if (e.code === "Space") { e.preventDefault(); playing ? stopAudio(false) : startPlayback(offsetSec); }
    if (e.key === "1") { activeSlot = "A"; playing ? applySlotGains() : startPlayback(offsetSec); }
    if (e.key === "2") { activeSlot = "B"; playing ? applySlotGains() : startPlayback(offsetSec); }
    if (e.key === "3") { activeSlot = "X"; playing ? applySlotGains() : startPlayback(offsetSec); }
    if (e.key === "4" && !document.getElementById("pref-box").offsetParent) recordVote("A");
    if (e.key === "5" && !document.getElementById("pref-box").offsetParent) recordVote("B");
  });

  const resp = await fetch("clips.json");
  clips = await resp.json();
  selectedClip = clips[0];
  document.getElementById("start-btn").disabled = false;
  applyLang(navigator.language.startsWith("zh") ? "zh" : navigator.language.startsWith("ja") ? "ja" : "en");
  loadCommunity();
});
