/*
  Copyright (c) 2021-2026 Magnus
  https://github.com/mp-se/espframework

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program. If not, see <https://www.gnu.org/licenses/>.
*/
#include <algorithm>
#include <cstring>
#include <templating.hpp>

constexpr auto TAG_REPEAT = "${repeat}";
constexpr auto TAG_SEPARATOR = "${separator}";
constexpr auto TAG_END = "${end}";

const char* TemplatingEngine::create(const char* base) {
  begin(base);
  return end();
}

bool TemplatingEngine::begin(const char* base) {
  freeMemory();

  const char* start = strstr(base, TAG_REPEAT);
  const char* stop = start ? strstr(start, TAG_END) : nullptr;

  if (!stop) {
    render(base);
    return false;
  }

  const String tpl(base);
  const int blockStart = start - base + strlen(TAG_REPEAT);
  const int blockEnd = stop - base;

  _hasBlock = true;
  _block = tpl.substring(blockStart, blockEnd);

  const int separator = _block.indexOf(TAG_SEPARATOR);
  if (separator >= 0) {
    _separator =
        render(_block.substring(separator + strlen(TAG_SEPARATOR)).c_str());
    _block = _block.substring(0, separator);
  }

  _after = render(stop + strlen(TAG_END));
  _body = render(tpl.substring(0, start - base).c_str());
  _body += render(_block.c_str());
  return true;
}

bool TemplatingEngine::addRepeat(size_t maxSize) {
  if (!_hasBlock) return false;

  const char* item = render(_block.c_str());
  if (_body.length() + _separator.length() + strlen(item) + _after.length() >
      maxSize)
    return false;

  _body += _separator;
  _body += item;
  return true;
}

const char* TemplatingEngine::end() {
  if (_hasBlock) {
    _output.reset();  // Not needed any more, the document can be large
    _body += _after;
    _after = String();
    _hasBlock = false;
    return _body.c_str();
  }

  return _output ? _output.get() : "";
}

const char* TemplatingEngine::render(const char* base) {
#if LOG_LEVEL == 6
  Log.verbose(F("TPL : Base '%s'." CR), base);
#endif

  // Insert data into template.
  transform(base);

#if LOG_LEVEL == 6
  Log.verbose(F("TPL : Transformed '%s'." CR),
              !_output.get() ? "" : _output.get());
#endif

  if (_output) return _output.get();

  return "";
}

// EOF
