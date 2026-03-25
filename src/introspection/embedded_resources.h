#pragma once

#include <string>

namespace neuromem {

// Returns the embedded Dashboard HTML page as a string.
// The HTML is self-contained with inline references to /static/dashboard.css and /static/dashboard.js.
std::string getEmbeddedDashboardHtml();

// Returns the embedded Dashboard CSS stylesheet.
std::string getEmbeddedDashboardCss();

// Returns the embedded Dashboard JavaScript application.
std::string getEmbeddedDashboardJs();

} // namespace neuromem
