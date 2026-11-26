#include "fixtures.h"
static const char english[] =
    "## Readable reply\nEnglish text uses **clear emphasis**, with readable paragraph spacing.\n\n"
    "- Keep the original detail page.\n- Use `PSRAM` for document memory.\n\n"
    "> The progress message is separate from the reply.\n\n"
    "### Code example\n```c\nif (reply) {\n    show_markdown(reply);\n}\n```\n\n"
    "A [source link](https://example.com) stays inside the document.\n\n"
    "**End of reply.** Scroll with the original page controls.";
static const char chinese[] =
    "## 中文正文\n这是**中文正文**的显示测试，重点内容使用粗体。\n\n"
    "- 保留原来的详情页。\n- 正文支持换行、引用和列表。\n\n"
    "> 进度说明与回复正文分开显示。\n\n"
    "### 代码示例\n```\n如果有回复：\n    显示正文\n```\n\n"
    "注意中文标点：“你好”，测试；完成。\n\n"
    "**正文结束。** 使用原来的滚动条阅读。";
static const char mixed[] =
    "## 中文与 English\n正文支持中文与 English，**重点内容 Bold** 使用独立字重。\n\n"
    "- 中文和 English 123 自然换行。\n- `PSRAM 内存` 与正文分别显示。\n\n"
    "> 进度 progress 与回复 reply 分开显示。\n\n"
    "### 代码 Code\n```c\n// 显示回复\nif (reply) {\n    show_markdown(reply);\n}\n```\n\n"
    "中文标点：“你好”，test；[参考 source](https://example.com)。\n\n"
    "**正文结束 / End.** 可以上下滚动阅读。";
static const char timing[] =
    "| 对比项时间 | |\n"
    "| --- | --- |\n"
    "| 当前屏幕刷新周期 | **16.33 ms** |\n"
    "| 稳定 60 FPS 的单帧预算 | **16.67 ms** |\n"
    "| 详情切换的常见窗口最长帧 | **107～110 ms** |\n"
    "| 本轮最严重一帧 | **118 ms** |\n"
    "| 相比屏幕周期多出的时间 | **101.67 ms** |\n";
static const char explanation[] =
    "不是。**Markdown 解析用的是 MD4C，显示用的是 LVGL。**\n\n- **MD4C**：识别标题、加粗、表格、代码块等 Markdown 结构。\n- **LVGL**：用现有 Spangroup、容器、字体和样式把这些结构画出来。\n\n所以这套是 **MD4C 解析器＋LVGL 渲染适配层**，不是 LVGL 自带的 Markdown 解析器。";
static const char codex_reply[] =
    "**通常是带 Markdown 标记的文本**，例如加粗、列表、代码块、链接和表格。你刚才复制的回复就是这种形式。\n\n接口传输时，它仍是 `agentMessage.text` 字符串，并不是排版好的页面。[官方接口说明](https://learn.chatgpt.com/docs/app-server)\n\n因此你的链路可以这样处理：\n\n**保留回复原文 → 下发给 P4 → MD4C 解析 → LVGL 显示。**\n\n但不保证每条回复都包含 Markdown，也可能有 Codex 专用引用或特殊标记。普通文本直接显示；暂不支持的格式需要保留可读文字。另外，672 字节截断可能切断 Markdown 标记，渲染器要能容忍不完整输入。";
static const char english_reference[] =
    "**It's usually text with Markdown markup**, like bold, lists, code blocks, links, and tables. The reply you just copied is this format.\n\n"
    "When transmitted over the API, it's still just an `agentMessage.text` string — not a laid-out page. [Official API docs](https://learn.chatgpt.com/docs/app-server)\n\n"
    "So your pipeline can handle it like this:\n\n"
    "**Keep the raw reply → send to P4 → parse with MD4C → render in LVGL.**\n\n"
    "There's no guarantee every reply contains Markdown — it may also have Codex-specific quoting or special markers. Plain text displays as-is; unsupported formats need to keep readable text. Also, a 672-byte truncation can cut a Markdown marker mid-way, so the renderer needs to tolerate incomplete input.";
static const char discount_reference[] =
    "## Discount module extracted\n\nChanges involved\n\n"
    "I pulled the discount logic out of Invoice.process into a standalone module, **calculateDiscount()**. The original method signature is unchanged, so every existing caller keeps working without edits. See [official API docs](https://example.com) for details.\n\n"
    "```js\nfunction calculateDiscount(cart) {\n  return applyRules(cart.items);\n}\n```\n\n"
    "- Ran the full billing test suite — 14/14 passing\n- Kept the old interface, no breaking changes\n- Covered stacked-coupon and discount-combo cases";
static const char typography_reference[] =
    "# Heading 1\n\n## Heading 2\n\n### Heading 3\n\n**This word is bold**\n\n"
    "This is regular body copy at reading size.\n\n[This is a link](https://example.com)\n\n"
    "`inline code()`\n\n- First item\n- Second item\n- Third item\n\n"
    "> This is a quoted line from the agent.\n\n```js\nfunction run() {\n  return true;\n}\n```";
_Static_assert(sizeof(english_reference)<=4097,"Reference exceeds parser capacity");
static const char long_table[] =
    "| 顺序修改项具体方案验收标准 |         |                                                                        |                           |\n"
    "| ------------- | ------- | ---------------------------------------------------------------------- | ------------------------- |\n"
    "| 1             | 修正过时测试  | 更新 `settings_hostlink_dispatch_contract_test.sh`，对应现有带超时的就绪检查，保留配置分发验证 | 全量 host 测试入口通过，不靠删除断言绕过失败 |\n"
    "| 2             | 补创建失败处理 | `voice_beam_create()` 检查 Canvas 创建结果；失败时释放已申请的缓冲和模型，向上传递失败             | 故障注入下无空指针访问、资源泄漏或假成功      |\n"
    "| 3             | 补齐回归覆盖  | 将关键录音与切页检查固化：监听→录音→转写、停止重启、录音时切页、History 反向切页                          | 无残留、位置连续，录音始终限制在 63px 顶栏  |\n"
    "| 4             | 更新验证记录  | 补充当前 V4 实测结果，明确状态投影与真实音量响应的区别                                          | 文档与实际覆盖范围一致               |\n"
;
static const char long_table_wire[] = "| 顺序修改项具体方案验收标准 |         |                                                                        |                           |\n| ------------- | ------- | -----------------------------------------";
_Static_assert(sizeof(codex_reply)<=4097,"Full simulator preview exceeds parser capacity");
_Static_assert(sizeof(explanation)<=673,"Explanation exceeds reply capacity");
_Static_assert(sizeof(timing)<=673,"Table demo exceeds reply capacity");
_Static_assert(sizeof(english)<=673,"English demo exceeds reply capacity");
_Static_assert(sizeof(chinese)<=673,"Chinese demo exceeds reply capacity");
_Static_assert(sizeof(mixed)<=673,"Mixed demo exceeds reply capacity");
const char *sv_md_sample(unsigned index) { return index==9?long_table:index==10?long_table_wire:index==6?english_reference:index==7?discount_reference:index==8?typography_reference:index==0?english:index==1?chinese:index==3?timing:index==4?explanation:index==5?codex_reply:mixed; }
const char *sv_md_sample_name(unsigned index) { return index==9?"long-table":index==10?"long-table-wire":index==6?"english-reference":index==7?"discount":index==8?"typography":index==0?"english":index==1?"chinese":index==3?"table":index==4?"explanation":index==5?"codex":"mixed"; }

/* Simulator-only full-document preview. Never changes the wire/task capacities. */
#include <string.h>
static unsigned selected_sample=2;
void sv_md_sample_select(unsigned index) { selected_sample=index; }
const char *sv_md_sim_full_reply(const char *preview) {
    const char *full=sv_md_sample(selected_sample);
    if(selected_sample>=5 && preview && preview[0] &&
       strlen(preview)<=strlen(full) && !strncmp(full,preview,strlen(preview))) return full;
    return preview;
}
