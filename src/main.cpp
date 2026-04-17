#include <Arduino.h>
#include "SPIFFS.h"
#include "AudioFileSourceSPIFFS.h"
#include "AudioGeneratorMP3.h"
#include "AudioOutputI2S.h"
#include <vector>

// I2S 引脚（MAX98357A）
#define I2S_DOUT 11
#define I2S_BCLK 12
#define I2S_LRC  13

// ADC 引脚
#define ADC_PIN 4

AudioGeneratorMP3 *mp3 = nullptr;
AudioFileSourceSPIFFS *file = nullptr;
AudioOutputI2S *out = nullptr;

std::vector<String> songs;
int currentSong = 0;
String lastKey = "";

// 播放状态：ANNOUNCING=先播报曲名，PLAYING=播放歌曲
enum PlayState { ANNOUNCING, PLAYING };
PlayState playState = PLAYING;

// ========================
// 从文件路径提取不含扩展名的文件名
// 例："/shaker.mp3" → "shaker"
// ========================
String getSongName(const String &path) {
    int slash = path.lastIndexOf('/');
    int dot   = path.lastIndexOf('.');
    if (dot <= slash) dot = path.length();
    return path.substring(slash + 1, dot);
}

// ========================
// 按键映射
// ========================
String getKey(int v) {
    if (v > 3900) return "NONE";
    if (v > 3000) return "A";
    if (v > 2250) return "B";
    if (v > 1600) return "C";
    if (v > 600)  return "D";
    return "E";
}

// ========================
// 启动某个文件的播放（内部）
// ========================
static void startFile(const String &path) {
    if (!mp3 || !out) return;
    if (mp3->isRunning()) mp3->stop();
    if (file) { delete file; file = nullptr; }
    file = new AudioFileSourceSPIFFS(path.c_str());
    mp3->begin(file, out);
}

// ========================
// 切换歌曲：先播报曲名公告，再播歌曲
// 公告文件命名规则：/ann_<歌名>.mp3
// 若公告文件不存在，则直接播放歌曲
// ========================
void playSong(int index) {
    String name = getSongName(songs[index]);
    String annPath = "/ann_" + name + ".mp3";

    Serial.print("切换到: ");
    Serial.println(name);

    if (SPIFFS.exists(annPath)) {
        Serial.print("播报: ");
        Serial.println(annPath);
        startFile(annPath);
        playState = ANNOUNCING;
    } else {
        startFile(songs[index]);
        playState = PLAYING;
    }
}

// ========================
// 初始化
// ========================
void setup() {
    Serial.begin(115200);

    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);

    // 初始化 SPIFFS
    if (!SPIFFS.begin(true)) {
        Serial.println("SPIFFS 挂载失败");
        return;
    }
    Serial.println("SPIFFS OK");

    // 枚举所有 .mp3 文件（排除播报文件 ann_*.mp3）
    File root = SPIFFS.open("/");
    File f = root.openNextFile();
    while (f) {
        String name = f.name();
        if (name.endsWith(".mp3") && !name.startsWith("ann_")
                                  && !name.startsWith("/ann_")) {
            if (!name.startsWith("/")) name = "/" + name;
            songs.push_back(name);
        }
        f = root.openNextFile();
    }

    if (songs.empty()) {
        Serial.println("未找到 MP3 文件");
        return;
    }

    Serial.print("找到 ");
    Serial.print(songs.size());
    Serial.println(" 首歌曲");

    // I2S 输出
    out = new AudioOutputI2S();
    out->SetPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
    out->SetGain(1.0);  // 音量 0.0~1.0

    // MP3 解码器
    mp3 = new AudioGeneratorMP3();
    file = new AudioFileSourceSPIFFS(songs[currentSong].c_str());
    mp3->begin(file, out);
}

// ========================
// 主循环
// ========================
void loop() {
    // 音频播放逻辑（需尽可能频繁调用）
    if (mp3 && out) {
        if (mp3->isRunning()) {
            if (!mp3->loop()) {
                mp3->stop();
            }
        } else {
            if (playState == ANNOUNCING) {
                // 播报结束，开始播放歌曲
                Serial.print("播放: ");
                Serial.println(getSongName(songs[currentSong]));
                startFile(songs[currentSong]);
                playState = PLAYING;
            } else {
                // 歌曲播完，循环播放当前曲目
                startFile(songs[currentSong]);
            }
        }
    }

    // 按键检测（每 50ms 采样一次，不阻塞音频）
    static unsigned long lastKeyTime = 0;
    unsigned long now = millis();
    if (now - lastKeyTime >= 50) {
        lastKeyTime = now;

        int adcValue = analogRead(ADC_PIN);
        String key = getKey(adcValue);

        if (key != lastKey) {
            Serial.print("ADC: ");
            Serial.print(adcValue);
            Serial.print("  KEY: ");
            Serial.println(key);

            if (key == "E") {
                // 轮询切换到下一首
                currentSong = (currentSong + 1) % (int)songs.size();
                playSong(currentSong);
            } else if (key == "A" || key == "B" || key == "C" || key == "D") {
                Serial.println(key);
            }

            lastKey = key;
        }
    }
}