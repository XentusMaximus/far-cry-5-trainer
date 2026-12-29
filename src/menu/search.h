#pragma once
#include "widgets.h"

// Finds a control by its name or by other words for it.
namespace search {

struct Feature {
    const char *page, *card, *row;  // as in menu.cpp. Without a row it is the whole card
    const char* words;              // others that find it
    const char* under;              // the row that makes this one appear, or for a card the row to point at
};
extern const Feature kFeatures[];
extern const int kFeatureCount;

bool Open();
void Close();
void Button();                // the magnifying glass
void Field();                 // the text box, over the whole current window
bool Typed();                 // there is something to look for, so the results are shown instead of the page
const Feature* Results(ui::Icon (*icon)(const char* page));  // the one that was chosen, or null

}  // namespace search
