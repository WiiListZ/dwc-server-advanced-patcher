#pragma once

#include "markdown.hpp"

// drawMarkdown shows parsed Markdown in the width that is available. Links
// open in the browser.
void drawMarkdown(const std::vector<markdown::Block>& blocks);
