#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

// 本地离线音效引擎：
//   - 所有提示音都由程序用纯数学合成，在内存中生成标准 PCM WAV，
//     不依赖任何外部音频文件、不需要联网、不增加第三方版权素材。
//   - Windows 下通过 winmm 的 PlaySound 以 SND_MEMORY | SND_ASYNC 播放，
//     不占用额外的 QtMultimedia 模块，内存与 CPU 占用都可以忽略。
namespace Sound {

// 番茄完成时可选的提示音风格（设置页下拉框按此顺序展示）。
QStringList styleIds();                 // celebrate / chime / marimba / drop / musicbox
QString styleLabel(const QString &id);  // 中文名称
QString styleDesc(const QString &id);   // 一句话描述
QString normalizeStyle(const QString &id);

// 生成（或从缓存取）指定提示音的 WAV 字节。cue 可以是上面的风格 id，
// 也可以是 "nudge"（静止提醒）/ "warning"（分心警告）/ "ask"（待确认）。
QByteArray wavData(const QString &cue);

// 播放。
void playFinish(const QString &styleId);
void preview(const QString &styleId);
void playNudge();
void playWarning();
void playAsk();
void stop();

// 在空闲时预生成全部音效，避免第一次触发时出现生成延迟。
void warmUp();

} // namespace Sound