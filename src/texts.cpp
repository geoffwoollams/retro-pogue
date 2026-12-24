#include "texts.h"

#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace pogue::texts {

namespace {

struct Words
{
  const char* language;
  const char* text[COUNT];
};

const Words ALL[] = {
  {"en", {"Play Together", "Looking for Others…", "Connected"}},
  {"mi", {"Tākaro Tahi", "E rapu ana i ētahi atu…", "Kua tūhonoa"}},
  {"zh-CN", {"一起玩", "正在寻找其他玩家…", "已连接"}},
  {"fr", {"Jouer ensemble", "Recherche d'autres joueurs…", "Connecté"}},
  {"ru", {"Играть вместе", "Поиск других игроков…", "Подключено"}},
  {"es", {"Jugar juntos", "Buscando a otros…", "Conectado"}},
  {"pt-BR", {"Jogar juntos", "Procurando outras pessoas…", "Conectado"}},
  {"de", {"Zusammen spielen", "Mitspieler werden gesucht…", "Verbunden"}},
  {"ja", {"いっしょに遊ぶ", "ほかの人を探しています…", "接続しました"}},
  {"ko", {"함께 플레이", "다른 사람을 찾는 중…", "연결됨"}},
  {"it", {"Gioca insieme", "Ricerca di altri giocatori…", "Connesso"}},
  {"pl", {"Graj razem", "Szukanie innych graczy…", "Połączono"}},
  {"uk", {"Грати разом", "Пошук інших гравців…", "З'єднано"}},
  {"tr", {"Birlikte oyna", "Başkaları aranıyor…", "Bağlandı"}},
  {"en-x-pirate", {"Sail Together", "Scannin' the Horizon…", "Lashed Together"}},
};

const Words* s_words = ALL;

// As the menu does: that language, or the same one of another country
const Words* Find(std::string wanted)
{
  wanted = wanted.substr(0, wanted.find_first_of(".@"));
  for (char& c : wanted)
    if (c == '_') c = '-';
  for (const Words& words : ALL)
    if (!strcasecmp(words.language, wanted.c_str())) return &words;
  const std::string base = wanted.substr(0, wanted.find('-'));
  for (const Words& words : ALL)
    if (const size_t length = std::strcspn(words.language, "-"); std::strcmp(words.language, "en-x-pirate") && length == base.size() &&
        !strncasecmp(words.language, base.c_str(), length))
      return &words;
  return nullptr;
}

const Words* FromDesktop()
{
  const auto get = [](const char* name) { const char* value = std::getenv(name); return std::string(value ? value : ""); };
  std::string list = get("LANGUAGE") + ":";
  for (size_t at; (at = list.find(':')) != list.npos; list.erase(0, at + 1))
    if (const Words* words = at ? Find(list.substr(0, at)) : nullptr) return words;
  for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"})
    if (const std::string value = get(name); !value.empty()) return Find(value);
  return nullptr;
}

} // namespace

void Choose(const std::string& wanted)
{
  s_words = wanted.empty() ? nullptr : Find(wanted);
  if (!s_words) s_words = FromDesktop();
  if (!s_words) s_words = ALL;
}

const char* Say(Text text) { return s_words->text[text]; }

} // namespace pogue::texts
