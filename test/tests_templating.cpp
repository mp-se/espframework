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
#include <AUnit.h>
#include <templating.hpp>

test(TemplatingEngine_SimpleReplace) {
  TemplatingEngine tpl;
  tpl.setVal("${name}", "World");
  const char* result = tpl.create("Hello, ${name}!");
  assertEqual(String(result), String("Hello, World!"));
}

test(TemplatingEngine_MultipleReplace) {
  TemplatingEngine tpl;
  tpl.setVal("${adj}", "awesome");
  tpl.setVal("${noun}", "framework");
  const char* result = tpl.create("This is an ${adj} ${noun}.");
  assertEqual(String(result), String("This is an awesome framework."));
}

test(TemplatingEngine_IntAndFloat) {
  TemplatingEngine tpl;
  tpl.setVal("${int}", 42);
  tpl.setVal("${float}", 3.14f, 2);
  const char* result = tpl.create("Int: ${int}, Float: ${float}");
  assertTrue(String(result).startsWith("Int: 42, Float: 3.14"));
}

// The number of items is not known by the template
static String repeatTemplate(const char* base, int items,
                             size_t maxSize = 1000) {
  TemplatingEngine tpl;
  tpl.setVal("${id}", String("x"));
  tpl.setVal("${age}", 0);
  tpl.begin(base);
  for (int i = 1; i < items; i++) {
    tpl.setVal("${id}", String("old"));
    tpl.setVal("${age}", i * 10);
    if (!tpl.addRepeat(maxSize)) break;
  }
  return String(tpl.end());
}

test(TemplatingEngine_RepeatJson) {
  const char* base =
      "{\"ID\":\"${id}\",\"r\":[${repeat}{\"age\":${age}}${separator},${end}],"
      "\"end\":\"${id}\"}";
  assertEqual(repeatTemplate(base, 1),
              String("{\"ID\":\"x\",\"r\":[{\"age\":0}],\"end\":\"x\"}"));
  assertEqual(repeatTemplate(base, 3),
              String("{\"ID\":\"x\",\"r\":[{\"age\":0},{\"age\":10},{\"age\":20}],"
                     "\"end\":\"x\"}"));
}

test(TemplatingEngine_RepeatNoSeparator) {
  assertEqual(repeatTemplate("a\n${repeat}${id},${age}\n${end}", 3),
              String("a\nx,0\nold,10\nold,20\n"));
  assertEqual(repeatTemplate("${repeat}${end}", 3), String(""));
}

// Handled as a template without a block
test(TemplatingEngine_RepeatNoBlock) {
  assertEqual(repeatTemplate("${id}-${age}", 3), String("x-0"));
  assertEqual(repeatTemplate("${repeat}${age}", 3), String("${repeat}0"));
  assertEqual(repeatTemplate("${end}${age}${repeat}", 3),
              String("${end}0${repeat}"));
  assertEqual(repeatTemplate("", 3), String(""));
}

// Items that do not fit are left out, the document is still complete
test(TemplatingEngine_RepeatMaxSize) {
  const char* base = "[${repeat}${age}${separator},${end}]";
  assertEqual(repeatTemplate(base, 5, 9), String("[0,10,20]"));
  assertEqual(repeatTemplate(base, 5, 8), String("[0,10]"));
  assertEqual(repeatTemplate(base, 5, 0), String("[0]"));
}

// The block is written once, and nothing is left for the next document
test(TemplatingEngine_RepeatCreate) {
  TemplatingEngine tpl;
  tpl.setVal("${age}", 0);
  assertEqual(String(tpl.create("[${repeat}${age}${separator},${end}]")),
              String("[0]"));
  assertFalse(tpl.addRepeat(1000));
  assertEqual(String(tpl.create("${age}|")), String("0|"));
  assertFalse(tpl.addRepeat(1000));
}

// EOF
