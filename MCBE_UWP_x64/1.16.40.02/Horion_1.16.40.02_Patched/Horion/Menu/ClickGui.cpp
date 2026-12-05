#include "ClickGui.h"

#include "../Module/Modules/AutoBuilder.h"
#include "../Scripting/ScriptManager.h"
#include "../../Utils/Logger.h"
#include "../../Utils/Utils.h"
#include <Windows.h>

#include "../../Utils/Json.hpp"

bool isLeftClickDown = false;
bool isRightClickDown = false;
bool shouldToggleLeftClick = false;  // If true, toggle the focused module
bool shouldToggleRightClick = false;
bool resetStartPos = true;
bool initialised = false;
int scrollingDirection = 0;

struct SavedWindowSettings {
	vec2_t pos = {-1, -1};
	bool isExtended = true;
	const char* name = "";
};

std::map<unsigned int, std::shared_ptr<ClickWindow>> windowMap;
std::map<unsigned int, SavedWindowSettings> savedWindowSettings;

bool isDragging = false;
unsigned int draggedWindow = -1;
vec2_t dragStart = vec2_t();

unsigned int focusedElement = -1;
bool isFocused = false;

static constexpr float textPadding = 1.0f;
static constexpr float textSize = 0.85f;
static constexpr float textHeight = textSize * 10.0f;
static constexpr float categoryMargin = 0.5f;
static constexpr float paddingRight = 13.5f;
static constexpr float crossSize = textHeight / 2.f;
static constexpr float crossWidth = 0.3f;
static constexpr float backgroundAlpha = 1;
static constexpr float SCROLL_STEP = 20.0f;  // pixels per mouse-wheel notch
static const MC_Color selectedModuleColor = MC_Color(28, 107, 201);
static const MC_Color moduleColor = MC_Color(13, 29, 48);

float currentYOffset = 0;
float currentXOffset = 0;

int timesRendered = 0;

// ClickGui text settings. Only one field can be edited at a time; the buffer is
// committed to the module's std::string on Enter, on focus loss or when the GUI closes.
static SettingEntry* activeTextSetting = nullptr;
static std::string textEditBuffer;
static vec4_t activeTextFieldRect = vec4_t(0, 0, 0, 0);

// The module whose Keybind row is currently waiting for a key. Only one row can
// listen at a time; clicking the same row again clears the binding.
static std::shared_ptr<IModule> keybindCaptureModule;
static vec4_t activeKeybindRect = vec4_t(0, 0, 0, 0);

// Cursor and selection for the active text field. Cursor is a byte offset into
// textEditBuffer; anchor is where a Shift-selection started. Equal means no
// selection. The input is ASCII-only, so byte offsets map 1:1 to characters.
static size_t textEditCursor = 0;
static size_t textEditAnchor = 0;

static bool textEditHasSelection() {
	return textEditCursor != textEditAnchor;
}

static size_t textEditSelectionStart() {
	return textEditCursor < textEditAnchor ? textEditCursor : textEditAnchor;
}

static size_t textEditSelectionEnd() {
	return textEditCursor < textEditAnchor ? textEditAnchor : textEditCursor;
}

static void textEditResetCursor() {
	textEditCursor = textEditBuffer.size();
	textEditAnchor = textEditCursor;
}

static void textEditEraseSelection() {
	if (!textEditHasSelection())
		return;
	const size_t start = textEditSelectionStart();
	const size_t end = textEditSelectionEnd();
	textEditBuffer.erase(start, end - start);
	textEditCursor = start;
	textEditAnchor = start;
}

// Insert clipboard/typed text at the cursor, replacing the selection. Control
// characters are dropped and the field stays within the same 256-byte limit.
static void textEditInsert(const std::string& text) {
	textEditEraseSelection();
	if (textEditCursor > textEditBuffer.size())
		textEditCursor = textEditBuffer.size();

	const size_t room = textEditBuffer.size() < 256 ? 256 - textEditBuffer.size() : 0;
	if (room == 0)
		return;

	std::string filtered;
	for (char c : text) {
		if (c >= 0x20 && c < 0x7F)
			filtered.push_back(c);
		if (filtered.size() >= room)
			break;
	}
	textEditBuffer.insert(textEditCursor, filtered);
	textEditCursor += filtered.size();
	textEditAnchor = textEditCursor;
}

static size_t textEditPrevWord(size_t pos) {
	if (pos == 0 || textEditBuffer.empty())
		return 0;
	if (pos > textEditBuffer.size())
		pos = textEditBuffer.size();
	pos--;
	while (pos > 0 && textEditBuffer[pos] == ' ')
		pos--;
	while (pos > 0 && textEditBuffer[pos - 1] != ' ')
		pos--;
	return pos;
}

static size_t textEditNextWord(size_t pos) {
	const size_t size = textEditBuffer.size();
	if (pos >= size)
		return size;
	while (pos < size && textEditBuffer[pos] != ' ')
		pos++;
	while (pos < size && textEditBuffer[pos] == ' ')
		pos++;
	return pos;
}

static void textEditMoveCursor(size_t newPos, bool selecting) {
	if (newPos > textEditBuffer.size())
		newPos = textEditBuffer.size();
	textEditCursor = newPos;
	if (!selecting)
		textEditAnchor = newPos;
}

// Find the character boundary closest to a click inside the field.
static size_t textEditCursorFromX(float localX) {
	if (textEditBuffer.empty())
		return 0;

	float bestDistance = -1.0f;
	size_t bestIndex = textEditBuffer.size();
	for (size_t i = 0; i <= textEditBuffer.size(); i++) {
		std::string prefix = textEditBuffer.substr(0, i);
		float width = DrawUtils::getTextWidth(&prefix, textSize);
		float distance = width - localX;
		if (distance < 0)
			distance = -distance;
		if (bestDistance < 0 || distance < bestDistance) {
			bestDistance = distance;
			bestIndex = i;
		}
	}
	return bestIndex;
}

static char textKeyToChar(int key, bool shift) {
	if (key >= 'A' && key <= 'Z')
		return shift ? (char)key : (char)(key - 'A' + 'a');

	if (key >= '0' && key <= '9') {
		if (!shift)
			return (char)key;
		static const char* shiftedDigits = ")!@#$%^&*(";
		return shiftedDigits[key - '0'];
	}

	switch (key) {
	case VK_SPACE:      return ' ';
	case VK_OEM_MINUS:  return shift ? '_' : '-';
	case VK_OEM_PLUS:   return shift ? '+' : '=';
	case VK_OEM_4:      return shift ? '{' : '[';
	case VK_OEM_6:      return shift ? '}' : ']';
	case VK_OEM_5:      return shift ? '|' : '\\';
	case VK_OEM_1:      return shift ? ':' : ';';
	case VK_OEM_7:      return shift ? '"' : '\'';
	case VK_OEM_COMMA:  return shift ? '<' : ',';
	case VK_OEM_PERIOD: return shift ? '>' : '.';
	case VK_OEM_2:      return shift ? '?' : '/';
	case VK_OEM_3:      return shift ? '~' : '`';
	default:            return 0;
	}
}

static void commitActiveTextSetting() {
	if (activeTextSetting != nullptr && activeTextSetting->value != nullptr && activeTextSetting->value->text != nullptr)
		*activeTextSetting->value->text = textEditBuffer;
	activeTextSetting = nullptr;
	textEditBuffer.clear();
	textEditCursor = 0;
	textEditAnchor = 0;
	activeTextFieldRect = vec4_t(0, 0, 0, 0);
}

static bool isKeybindModifierKey(int key) {
	return key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU;
}

static int currentKeybindModifiers() {
	int modifiers = 0;
	if (GameData::isKeyDown(VK_CONTROL))
		modifiers |= KEYBIND_MOD_CTRL;
	if (GameData::isKeyDown(VK_SHIFT))
		modifiers |= KEYBIND_MOD_SHIFT;
	if (GameData::isKeyDown(VK_MENU))
		modifiers |= KEYBIND_MOD_ALT;
	return modifiers;
}

static void cancelKeybindCapture() {
	keybindCaptureModule.reset();
	activeKeybindRect = vec4_t(0, 0, 0, 0);
}

static void handleKeybindCaptureKey(int key) {
	if (keybindCaptureModule == nullptr)
		return;

	if (key == VK_ESCAPE) {
		cancelKeybindCapture();
		return;
	}

	if (key == VK_BACK || key == VK_DELETE) {
		keybindCaptureModule->setKeybind(0, 0);
		cancelKeybindCapture();
		return;
	}

	// Wait for a real key: Ctrl/Shift/Alt alone cannot be the main key.
	if (isKeybindModifierKey(key))
		return;

	keybindCaptureModule->setKeybind(key, currentKeybindModifiers());
	cancelKeybindCapture();
}

static void handleTextEditKey(int key) {
	if (activeTextSetting == nullptr)
		return;

	if (key == VK_RETURN) {
		commitActiveTextSetting();
		return;
	}
	if (key == VK_ESCAPE) {
		// Keep what was typed, then close the GUI in the same press so the
		// value is never lost when the player hides the ClickGui.
		commitActiveTextSetting();
		auto clickGuiMod = moduleMgr->getModule<ClickGuiMod>();
		if (clickGuiMod != nullptr)
			clickGuiMod->setEnabled(false);
		return;
	}

	const bool shift = GameData::isKeyDown(VK_SHIFT);
	const bool ctrl = GameData::isKeyDown(VK_CONTROL);

	// Formatting and navigation shortcuts.
	if (ctrl) {
		if (key == 'A') {
			textEditAnchor = 0;
			textEditCursor = textEditBuffer.size();
			return;
		}
		if (key == 'C') {
			if (textEditHasSelection()) {
				std::string selected = textEditBuffer.substr(textEditSelectionStart(),
				                                             textEditSelectionEnd() - textEditSelectionStart());
				Utils::setClipboardText(selected);
			}
			return;
		}
		if (key == 'X') {
			if (textEditHasSelection()) {
				std::string selected = textEditBuffer.substr(textEditSelectionStart(),
				                                             textEditSelectionEnd() - textEditSelectionStart());
				Utils::setClipboardText(selected);
				textEditEraseSelection();
			}
			return;
		}
		if (key == 'V') {
			textEditInsert(Utils::getClipboardText());
			return;
		}
	}

	if (key == VK_LEFT) {
		if (!shift && textEditHasSelection())
			textEditMoveCursor(textEditSelectionStart(), false);
		else
			textEditMoveCursor(ctrl ? textEditPrevWord(textEditCursor) : (textEditCursor > 0 ? textEditCursor - 1 : 0), shift);
		return;
	}
	if (key == VK_RIGHT) {
		if (!shift && textEditHasSelection())
			textEditMoveCursor(textEditSelectionEnd(), false);
		else
			textEditMoveCursor(ctrl ? textEditNextWord(textEditCursor) : (textEditCursor < textEditBuffer.size() ? textEditCursor + 1 : textEditBuffer.size()), shift);
		return;
	}
	if (key == VK_HOME) {
		textEditMoveCursor(0, shift);
		return;
	}
	if (key == VK_END) {
		textEditMoveCursor(textEditBuffer.size(), shift);
		return;
	}

	if (key == VK_BACK) {
		if (textEditHasSelection()) {
			textEditEraseSelection();
			return;
		}
		if (textEditCursor == 0)
			return;
		const size_t start = ctrl ? textEditPrevWord(textEditCursor) : textEditCursor - 1;
		textEditBuffer.erase(start, textEditCursor - start);
		textEditCursor = start;
		textEditAnchor = start;
		return;
	}
	if (key == VK_DELETE) {
		if (textEditHasSelection()) {
			textEditEraseSelection();
			return;
		}
		if (textEditCursor >= textEditBuffer.size())
			return;
		const size_t end = ctrl ? textEditNextWord(textEditCursor) : textEditCursor + 1;
		textEditBuffer.erase(textEditCursor, end - textEditCursor);
		textEditAnchor = textEditCursor;
		return;
	}

	char c = textKeyToChar(key, shift);
	if (c != 0) {
		std::string typed(1, c);
		textEditInsert(typed);
	}
}

// Draws the value inside a text field. While editing, the selection is
// highlighted and a caret is drawn at the cursor. Returns the visible width.
static float renderTextFieldValue(vec4_t field, std::string& value, bool editing) {
	vec2_t valuePos = vec2_t(field.x + textPadding, field.y + textPadding);
	const float textTop = field.y + 1.0f;
	const float textBottom = field.y + textHeight - 1.0f;

	if (!editing) {
		DrawUtils::drawText(valuePos, &value, MC_Color(1.0f, 1.0f, 1.0f), textSize);
		return DrawUtils::getTextWidth(&value, textSize);
	}

	const size_t selStart = textEditSelectionStart();
	const size_t selEnd = textEditSelectionEnd();
	if (selStart != selEnd) {
		std::string prefix = value.substr(0, selStart);
		std::string selected = value.substr(selStart, selEnd - selStart);
		const float x1 = valuePos.x + DrawUtils::getTextWidth(&prefix, textSize);
		const float x2 = x1 + DrawUtils::getTextWidth(&selected, textSize);
		DrawUtils::fillRectangle(vec4_t(x1, textTop, x2, textBottom), MC_Color(28, 107, 201), 0.65f);
	}

	DrawUtils::drawText(valuePos, &value, MC_Color(1.0f, 1.0f, 1.0f), textSize);

	if (((GetTickCount64() / 500) & 1) == 0) {
		const size_t caret = textEditCursor <= value.size() ? textEditCursor : value.size();
		std::string prefix = value.substr(0, caret);
		const float caretX = valuePos.x + DrawUtils::getTextWidth(&prefix, textSize);
		DrawUtils::fillRectangle(vec4_t(caretX, textTop, caretX + 1.0f, textBottom), MC_Color(1.0f, 1.0f, 1.0f), 1.0f);
	}

	return DrawUtils::getTextWidth(&value, textSize);
}

void ClickGui::getModuleListByCategory(Category category, std::vector<std::shared_ptr<IModule>>* modList) {
	auto lock = moduleMgr->lockModuleList();
	std::vector<std::shared_ptr<IModule>>* moduleList = moduleMgr->getModuleList();

	for (auto& it : *moduleList) {
		if (it->getCategory() == category)
			modList->push_back(it);
	}
}

std::shared_ptr<ClickWindow> ClickGui::getWindow(const char* name) {
	unsigned int id = Utils::getCrcHash(name);

	auto search = windowMap.find(id);
	if (search != windowMap.end()) {  // Window exists already
		return search->second;
	} else {  // Create window
		// TODO: restore settings for position etc
		std::shared_ptr<ClickWindow> newWindow = std::make_shared<ClickWindow>();
		newWindow->name = name;

		auto savedSearch = savedWindowSettings.find(id);
		if(savedSearch != savedWindowSettings.end()){ // Use values from config
			newWindow->isExtended = savedSearch->second.isExtended;
			if(savedSearch->second.pos.x > 0)
				newWindow->pos = savedSearch->second.pos;
		}

		windowMap.insert(std::make_pair(id, newWindow));
		return newWindow;
	}
}

std::shared_ptr<ClickModule> ClickGui::getClickModule(std::shared_ptr<ClickWindow> window, const char* name) {
	unsigned int id = Utils::getCrcHash(name);

	auto search = window->moduleMap.find(id);
	if (search != window->moduleMap.end()) {  // Window exists already
		return search->second;
	} else {  // Create window
		// TODO: restore settings for position etc
		std::shared_ptr<ClickModule> newModule = std::make_shared<ClickModule>();

		window->moduleMap.insert(std::make_pair(id, newModule));
		return newModule;
	}
}

void ClickGui::renderLabel(const char* text) {
}

void ClickGui::renderTooltip(std::string* text) {
	vec2_t windowSize = g_Data.getClientInstance()->getGuiData()->windowSize;
	vec2_t currentTooltipPos = vec2_t(5.f, windowSize.y - 15.f);
	float textWidth = DrawUtils::getTextWidth(text, textSize);
	vec2_t textPos = vec2_t(
		currentTooltipPos.x + textPadding,
		currentTooltipPos.y);
	vec4_t rectPos = vec4_t(
		currentTooltipPos.x - 2.f,
		currentTooltipPos.y - 2.f,
		currentTooltipPos.x + (textPadding * 2) + textWidth + 2.f,
		currentTooltipPos.y + textHeight + 2.f);
	DrawUtils::fillRectangle(rectPos, MC_Color(13, 29, 48), 1.0f);
	DrawUtils::drawRectangle(rectPos, MC_Color(255, 255, 255), 1.f, 0.5f);
	DrawUtils::drawText(textPos, text, MC_Color(255, 255, 255), textSize);
}

void ClickGui::renderCategory(Category category) {
	const char* categoryName = ClickGui::catToName(category);

	const std::shared_ptr<ClickWindow> ourWindow = getWindow(categoryName);

	// Reset Windows to pre-set positions to avoid confusion
	if (resetStartPos && ourWindow->pos.x <= 0) {
		float yot = g_Data.getGuiData()->windowSize.x;
		ourWindow->pos.y = 4;
		switch (category) {
		case Category::COMBAT:
			ourWindow->pos.x = 10.f;
			break;
		case Category::VISUAL:
			ourWindow->pos.x = yot / 7.f;
			break;
		case Category::MOVEMENT:
			ourWindow->pos.x = yot / 7.f * 2.f;
			break;
		case Category::PLAYER:
			ourWindow->pos.x = yot / 7.f * 3.f;
			break;
		case Category::WORLD:
			ourWindow->pos.x = yot / 7.f * 4.f;
			break;
		case Category::MISC:
			ourWindow->pos.x = yot / 7.f * 5.f;
			break;
		case Category::CUSTOM:
			ourWindow->pos.x = yot / 7.f * 6.f;
			break;
		}
	}

	const float xOffset = ourWindow->pos.x;
	const float yOffset = ourWindow->pos.y;
	vec2_t* windowSize = &ourWindow->size;
	currentXOffset = xOffset;
	currentYOffset = yOffset;

	// Get All Modules in our category
	std::vector<std::shared_ptr<IModule>> moduleList;
	getModuleListByCategory(category, &moduleList);

	// Get max width of all text
	{
		for (auto& it : moduleList) {
			std::string label = it->getModuleName();
			windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&label, textSize, Fonts::SMOOTH));
		}
	}

	const float xEnd = currentXOffset + windowSize->x + paddingRight;

	vec2_t mousePos = *g_Data.getClientInstance()->getMousePos();

	// Convert mousePos to visual Pos
	{
		vec2_t windowSize = g_Data.getClientInstance()->getGuiData()->windowSize;
		vec2_t windowSizeReal = g_Data.getClientInstance()->getGuiData()->windowSizeReal;

		mousePos = mousePos.div(windowSizeReal);
		mousePos = mousePos.mul(windowSize);
	}

	float categoryHeaderYOffset = currentYOffset;

	if (ourWindow->isInAnimation) {
		if (ourWindow->isExtended) {
			ourWindow->animation *= 0.85f;
			if (ourWindow->animation < 0.001f) {
				ourWindow->scrollY = 0; // reset scroll
				ourWindow->isInAnimation = false;
			}
				
		} else {
			ourWindow->animation = 1 - ((1 - ourWindow->animation) * 0.85f);
			if (1 - ourWindow->animation < 0.001f)
				ourWindow->isInAnimation = false;
		}
	}

	currentYOffset += textHeight + (textPadding * 2);

	// Pixel scrolling: the list is shifted up by scrollY and everything that
	// leaves the visible band is clipped, so the bottom of a module taller
	// than the screen can be reached. Module-index scrolling used to jump over
	// such a module entirely.
	const float contentTop = currentYOffset;
	const float viewBottom = g_Data.getGuiData()->heightGame - 5.f;
	if (!ourWindow->isInAnimation)
		currentYOffset -= ourWindow->scrollY;

	// Hit testing only counts inside the visible band, so clipped rows cannot
	// be clicked through.
	vec2_t hitPos = mousePos;
	if (mousePos.y < contentTop || mousePos.y > viewBottom)
		hitPos.y = -100000.f;

	// Loop through Modules to display em
	if (ourWindow->isExtended || ourWindow->isInAnimation) {
		if (ourWindow->isInAnimation) {
			currentYOffset -= ourWindow->animation * moduleList.size() * (textHeight + (textPadding * 2));
		}

		const float cutoffHeight = roundf(g_Data.getGuiData()->heightGame * 0.90f) + 0.5f /*fix flickering related to rounding errors*/;
		int moduleIndex = 0;
		DrawUtils::setClipRect(contentTop, viewBottom);
		for (auto& mod : moduleList) {
			moduleIndex++;
			float probableYOffset = (moduleIndex - 1) * (textHeight + (textPadding * 2));

			if (ourWindow->isInAnimation) { // Estimate, we don't know about module settings yet
				if (probableYOffset > cutoffHeight) {
					break;
				}
			}

			std::string textStr = mod->getModuleName();

			vec2_t textPos = vec2_t(
				currentXOffset + textPadding,
				currentYOffset + textPadding);
			vec4_t rectPos = vec4_t(
				currentXOffset,
				currentYOffset,
				xEnd,
				currentYOffset + textHeight + (textPadding * 2));

			// Layout always runs; the clip decides what is actually visible.
			const bool allowRender = true;

			// Background
			if (allowRender) {
				if (!ourWindow->isInAnimation && !isDragging && rectPos.contains(&hitPos)) {  // Is the Mouse hovering above us?
					DrawUtils::fillRectangle(rectPos, selectedModuleColor, backgroundAlpha);
					std::string tooltip = mod->getTooltip();
					static auto clickGuiMod = moduleMgr->getModule<ClickGuiMod>();
					if (clickGuiMod->showTooltips && !tooltip.empty())
						renderTooltip(&tooltip);
					if (shouldToggleLeftClick && !ourWindow->isInAnimation) {  // Are we being clicked?
						mod->toggle();
						shouldToggleLeftClick = false;
					}
				} else {
					DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);
				}
			}

			// Text
			if (allowRender)
				DrawUtils::drawText(textPos, &textStr, mod->isEnabled() ? MC_Color(255, 255, 255) : MC_Color(200, 200, 200), textSize);

			// Settings
			{
				std::vector<SettingEntry*>* settings = mod->getSettings();
				if (!settings->empty() && allowRender) {
					std::shared_ptr<ClickModule> clickMod = getClickModule(ourWindow, mod->getRawModuleName());
					if (rectPos.contains(&hitPos) && shouldToggleRightClick && !ourWindow->isInAnimation) {
						shouldToggleRightClick = false;
						clickMod->isExtended = !clickMod->isExtended;
					}

					GuiUtils::drawCrossLine(vec2_t(
												currentXOffset + windowSize->x + paddingRight - (crossSize / 2) - 1.f,
												currentYOffset + textPadding + (textHeight / 2)),
											MC_Color(255, 255, 255), crossWidth, crossSize, !clickMod->isExtended);

					currentYOffset += textHeight + (textPadding * 2);

					if (clickMod->isExtended) {
						float startYOffset = currentYOffset;
						for (auto setting : *settings) {
								if (strcmp(setting->name, "enabled") == 0 ||
								    strcmp(setting->name, "keybind") == 0 ||
								    strcmp(setting->name, "keybind mods") == 0)
								continue;
							// Mode-dependent settings stay registered (config keeps
							// working) but are not drawn unless their mode is active.
							if (setting->visibleWhen && !setting->visibleWhen())
								continue;

							vec2_t textPos = vec2_t(
								currentXOffset + textPadding + 5,
								currentYOffset + textPadding);

							// Incomplete, because we dont know the endY yet
							vec4_t rectPos = vec4_t(
								currentXOffset,
								currentYOffset,
								xEnd,
								0);

							switch (setting->valueType) {
							case ValueType::SEPARATOR_T: {
								// Non-interactive blue divider with the section title.
								const float rowH = textHeight + (textPadding * 2);
								rectPos.w = currentYOffset + rowH;
								DrawUtils::fillRectangle(rectPos, MC_Color(28, 107, 201), 0.35f);
								DrawUtils::fillRectangle(
								    vec4_t(currentXOffset, currentYOffset, xEnd, currentYOffset + 1.f),
								    selectedModuleColor, 1.f);

								std::string label = setting->name;
								windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&label, textSize) + 16);
								vec2_t labelPos = vec2_t(
								    currentXOffset + textPadding + 5,
								    currentYOffset + textPadding + 1.f);
								DrawUtils::drawText(labelPos, &label, MC_Color(225, 238, 255), textSize);
								currentYOffset += rowH;
							} break;
							case ValueType::BUTTON_T: {
								// Action button. The blue fill animates down after a press.
								// Extra vertical padding keeps the label inside the frame.
								const float rowH = textHeight + (textPadding * 6);
								rectPos.w = currentYOffset + rowH;
								DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);

								vec4_t button = vec4_t(
								    currentXOffset + 5,
								    currentYOffset + 2,
								    xEnd - textPadding,
								    currentYOffset + rowH - 2);
								const bool hovered = button.contains(&hitPos);

								float press = setting->buttonPress;
								press = press > 0.001f ? press * 0.86f : 0.f;
								if (press < 0.001f)
									press = 0.f;
								setting->buttonPress = press;

								DrawUtils::drawRectangle(button,
								                         hovered ? MC_Color(210, 228, 255) : MC_Color(140, 165, 200),
								                         1.f, 0.6f);
								if (press > 0.f) {
									vec4_t fill = vec4_t(button.x, button.y,
									                     button.x + (button.z - button.x) * press, button.w);
									DrawUtils::fillRectangle(fill, selectedModuleColor, backgroundAlpha);
									DrawUtils::drawRectangle(button, selectedModuleColor, 1.f, 1.f);
								}

								std::string label = setting->name;
								if (!label.empty())
									label[0] = (char)toupper((unsigned char)label[0]);
								const float labelWidth = DrawUtils::getTextWidth(&label, textSize);
								windowSize->x = fmax(windowSize->x, labelWidth + 16);
								vec2_t labelPos = vec2_t(
								    button.x + ((button.z - button.x) - labelWidth) * 0.5f,
								    button.y + (((button.w - button.y) - textHeight) * 0.5f));
								DrawUtils::drawText(labelPos, &label, MC_Color(255, 255, 255), textSize);

								if (hovered && shouldToggleLeftClick && !ourWindow->isInAnimation) {
									shouldToggleLeftClick = false;
									setting->value->_bool = true;
									setting->buttonPress = 1.f;
								}

								currentYOffset += rowH;
							} break;
							case ValueType::MODE_T: {
								// Compact vertical list of mutually exclusive modes. Every
								// row uses the normal setting background, so there is no
								// wide segmented bar and the window stays narrow.
								const int count = setting->modeCount > 0 ? setting->modeCount : 1;
								const int active = setting->value->_int;
								const float rowH = textHeight + (textPadding * 2);

								// Title row ("Mode:")
								rectPos.w = currentYOffset + rowH;
								DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);

								std::string label = setting->name;
								label += ':';
								windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&label, textSize) + 16);
								DrawUtils::drawText(
								    vec2_t(currentXOffset + textPadding + 5, currentYOffset + textPadding),
								    &label, MC_Color(1.f, 1.f, 1.f), textSize);
								currentYOffset += rowH;

								for (int i = 0; i < count; i++) {
									rectPos.y = currentYOffset;
									rectPos.w = currentYOffset + rowH;
									DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);

									vec4_t row = vec4_t(currentXOffset, currentYOffset, xEnd,
									                    currentYOffset + rowH);
									const bool hovered = row.contains(&hitPos);
									const bool isActive = active == i;

									// Small radio/checkbox marker on the left.
									vec4_t marker = vec4_t(
									    textPos.x + textPadding,
									    currentYOffset + textPadding,
									    textPos.x + textPadding + textHeight - (textPadding * 2),
									    currentYOffset + textPadding + textHeight - (textPadding * 2));
									DrawUtils::drawRectangle(marker, MC_Color(255, 255, 255),
									                         hovered ? 1.f : 0.8f, 0.5f);
									if (isActive)
										DrawUtils::fillRectangle(marker, selectedModuleColor, 1.f);

									std::string modeLabel =
									    setting->modeLabels[i] != nullptr ? setting->modeLabels[i] : "";
									const float labelWidth = DrawUtils::getTextWidth(&modeLabel, textSize);
									windowSize->x = fmax(windowSize->x, labelWidth + textHeight + 20.f);
									vec2_t modePos = vec2_t(marker.z + 5.f, currentYOffset + textPadding);
									DrawUtils::drawText(
									    modePos, &modeLabel,
									    isActive ? MC_Color(255, 255, 255) : MC_Color(190, 205, 225),
									    textSize);

									if (hovered && shouldToggleLeftClick && !ourWindow->isInAnimation) {
										shouldToggleLeftClick = false;
										setting->value->_int = i;
									}

									currentYOffset += rowH;
								}
							} break;
							case ValueType::BOOL_T: {
								rectPos.w = currentYOffset + textHeight + (textPadding * 2);
								DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);
								vec4_t selectableSurface = vec4_t(
									textPos.x + textPadding,
									textPos.y + textPadding,
									xEnd - textPadding,
									textPos.y + textHeight - textPadding);

								bool isFocused = selectableSurface.contains(&hitPos);
								// Logic
								{
									if (isFocused && shouldToggleLeftClick && !ourWindow->isInAnimation) {
										shouldToggleLeftClick = false;
										setting->value->_bool = !setting->value->_bool;
										if (setting->onChange)
											setting->onChange();
									}
								}
								// Checkbox
								{
									vec4_t boxPos = vec4_t(
										textPos.x + textPadding,
										textPos.y + textPadding,
										textPos.x + textHeight - textPadding,
										textPos.y + textHeight - textPadding);

									DrawUtils::drawRectangle(boxPos, MC_Color(255, 255, 255), isFocused ? 1 : 0.8f, 0.5f);

									if (setting->value->_bool) {
										DrawUtils::setColor(28, 107, 201, 1);
										boxPos.x += textPadding;
										boxPos.y += textPadding;
										boxPos.z -= textPadding;
										boxPos.w -= textPadding;
										DrawUtils::drawLine(vec2_t(boxPos.x, boxPos.y), vec2_t(boxPos.z, boxPos.w), 0.5f);
										DrawUtils::drawLine(vec2_t(boxPos.z, boxPos.y), vec2_t(boxPos.x, boxPos.w), 0.5f);
									}
								}
								textPos.x += textHeight + (textPadding * 2);
								// Text
								{
									// Convert first letter to uppercase for more friendlieness
									char name[0x21];
									sprintf_s(name, 0x21, "%s", setting->name);
									if (name[0] != 0)
										name[0] = toupper(name[0]);

									std::string elTexto = name;
									windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&elTexto, textSize) + 10 /* because we add 10 to text padding + checkbox*/);
									DrawUtils::drawText(textPos, &elTexto, isFocused ? MC_Color(1.0f, 1.0f, 1.0f) : MC_Color(0.8f, 0.8f, 0.8f), textSize);
									currentYOffset += textHeight + (textPadding * 2);
								}
							} break;
							case ValueType::FLOAT_T: {
								// Text and background
								{
									// Convert first letter to uppercase for more friendlieness
									char name[0x21];
									sprintf_s(name, 0x21, "%s:", setting->name);
									if (name[0] != 0)
										name[0] = toupper(name[0]);

									std::string elTexto = name;
									windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&elTexto, textSize) + 5 /* because we add 5 to text padding*/);
									DrawUtils::drawText(textPos, &elTexto, MC_Color(1.0f, 1.0f, 1.0f), textSize);
									currentYOffset += textPadding + textHeight;
									rectPos.w = currentYOffset;
									DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);
								}

								// Slider
								{
									vec4_t rect = vec4_t(
										currentXOffset + textPadding + 5,
										currentYOffset + textPadding,
										xEnd - textPadding,
										currentYOffset - textPadding + textHeight);

									// Visuals & Logic
									{
										rectPos.y = currentYOffset;
										rectPos.w += textHeight + (textPadding * 2);
										// Background
										const bool areWeFocused = rect.contains(&hitPos);

										DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);              // Background
										DrawUtils::drawRectangle(rect, MC_Color(1.0f, 1.0f, 1.0f), 1.f, backgroundAlpha);  // Slider background

										const float minValue = setting->minValue->_float;
										const float maxValue = setting->maxValue->_float - minValue;
										float value = (float) fmax(0, setting->value->_float - minValue);  // Value is now always > 0 && < maxValue
										if (value > maxValue)
											value = maxValue;
										value /= maxValue;  // Value is now in range 0 - 1
										const float endXlol = (xEnd - textPadding) - (currentXOffset + textPadding + 5);
										value *= endXlol;  // Value is now pixel diff between start of bar and end of progress

										// Draw Int
										{
											vec2_t mid = vec2_t(
												rect.x + ((rect.z - rect.x) / 2),
												rect.y - 0.2f
											);
											char str[10];
											sprintf_s(str, 10, "%.2f", setting->value->_float);
											std::string text = str;
											mid.x -= DrawUtils::getTextWidth(&text, textSize) / 2;

											DrawUtils::drawText(mid, &text, MC_Color(255, 255, 255), textSize);
										}

										// Draw Progress
										{
											rect.z = rect.x + value;
											DrawUtils::fillRectangle(rect, MC_Color(28, 107, 201), (areWeFocused || setting->isDragging) ? 1.f : 0.8f);
										}

										// Drag Logic
										{
											if (setting->isDragging) {
												if (isLeftClickDown && !isRightClickDown)
													value = mousePos.x - rect.x;
												else
													setting->isDragging = false;
											} else if (areWeFocused && shouldToggleLeftClick && !ourWindow->isInAnimation) {
												shouldToggleLeftClick = false;
												setting->isDragging = true;
											}
										}

										// Save Value
										{
											value /= endXlol;  // Now in range 0 - 1
											value *= maxValue;
											value += minValue;

											setting->value->_float = value;
											setting->makeSureTheValueIsAGoodBoiAndTheUserHasntScrewedWithIt();
										}
									}
									currentYOffset += textHeight + (textPadding * 2);
								}
							} break;
							case ValueType::INT_T: {

								
								// Text and background
								{
									// Convert first letter to uppercase for more friendlieness
									char name[0x21];
									sprintf_s(name, 0x21, "%s:", setting->name);
									if (name[0] != 0)
										name[0] = toupper(name[0]);

									std::string elTexto = name;
									windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&elTexto, textSize) + 5 /* because we add 5 to text padding*/);
									DrawUtils::drawText(textPos, &elTexto, MC_Color(1.0f, 1.0f, 1.0f), textSize);
									currentYOffset += textPadding + textHeight;
									rectPos.w = currentYOffset;
									DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);
								}
								// Slider
								{
									vec4_t rect = vec4_t(
										currentXOffset + textPadding + 5,
										currentYOffset + textPadding,
										xEnd - textPadding,
										currentYOffset - textPadding + textHeight);

									// Visuals & Logic
									{
										rectPos.y = currentYOffset;
										rectPos.w += textHeight + (textPadding * 2);
										// Background
										const bool areWeFocused = rect.contains(&hitPos);

										DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);              // Background
										DrawUtils::drawRectangle(rect, MC_Color(1.0f, 1.0f, 1.0f), 1.f, backgroundAlpha);  // Slider background

										const float minValue = (float)setting->minValue->_int;
										const float maxValue = (float)setting->maxValue->_int - minValue;
										float value = (float)fmax(0, setting->value->_int - minValue);  // Value is now always > 0 && < maxValue
										if (value > maxValue)
											value = maxValue;
										value /= maxValue;  // Value is now in range 0 - 1
										const float endXlol = (xEnd - textPadding) - (currentXOffset + textPadding + 5);
										value *= endXlol;  // Value is now pixel diff between start of bar and end of progress

										// Draw Int
										{
											vec2_t mid = vec2_t(
												rect.x + ((rect.z - rect.x) / 2),
												rect.y - 0.2f  // Hardcoded ghetto
											);
											char str[10];
											sprintf_s(str, 10, "%i", setting->value->_int);
											std::string text = str;
											mid.x -= DrawUtils::getTextWidth(&text, textSize) / 2;

											DrawUtils::drawText(mid, &text, MC_Color(255, 255, 255), textSize);
										}

										// Draw Progress
										{
											rect.z = rect.x + value;
											DrawUtils::fillRectangle(rect, MC_Color(28, 107, 201), (areWeFocused || setting->isDragging) ? 1.f : 0.8f);
										}

										// Drag Logic
										{
											if (setting->isDragging) {
												if (isLeftClickDown && !isRightClickDown)
													value = mousePos.x - rect.x;
												else
													setting->isDragging = false;
											} else if (areWeFocused && shouldToggleLeftClick && !ourWindow->isInAnimation) {
												shouldToggleLeftClick = false;
												setting->isDragging = true;
											}
										}

										// Save Value
										{
											value /= endXlol;  // Now in range 0 - 1
											value *= maxValue;
											value += minValue;

											setting->value->_int = (int)roundf(value);
											setting->makeSureTheValueIsAGoodBoiAndTheUserHasntScrewedWithIt();
										}
									}
									currentYOffset += textHeight + (textPadding * 2);
								}
							} break;
							case ValueType::TEXT_T: {
								if (setting->inlineLabel) {
									// Compact row: "X: [value]" on one line. Used by
									// the X/Y/Z schematic coordinate fields.
									const float rowH = textHeight + (textPadding * 2);
									rectPos.w = currentYOffset + rowH;
									DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);

									char name[0x21];
									sprintf_s(name, 0x21, "%s:", setting->name);
									if (name[0] != 0)
										name[0] = toupper(name[0]);
									std::string label = name;
									const float labelWidth = DrawUtils::getTextWidth(&label, textSize);
									DrawUtils::drawText(vec2_t(textPos.x, textPos.y), &label,
									                    MC_Color(1.0f, 1.0f, 1.0f), textSize);

									vec4_t field = vec4_t(
										textPos.x + labelWidth + 5.f,
										textPos.y,
										xEnd - textPadding,
										textPos.y + textHeight);

									const bool editing = (activeTextSetting == setting);
									std::string value;
									if (editing)
										value = textEditBuffer;
									else if (setting->value != nullptr && setting->value->text != nullptr)
										value = *setting->value->text;

									if (value.empty() && !editing)
										value = "(empty)";

									windowSize->x = fmax(windowSize->x,
									                     labelWidth + DrawUtils::getTextWidth(&value, textSize) + 25.f);
									DrawUtils::drawRectangle(field, MC_Color(1.0f, 1.0f, 1.0f), editing ? 1.0f : 0.8f, 0.5f);

									renderTextFieldValue(field, value, editing);

									if (field.contains(&hitPos) && shouldToggleLeftClick && !ourWindow->isInAnimation) {
										shouldToggleLeftClick = false;
										if (!editing) {
											commitActiveTextSetting();
											activeTextSetting = setting;
											textEditBuffer = (setting->value != nullptr && setting->value->text != nullptr) ? *setting->value->text : "";
											textEditResetCursor();
										}
									}

									if (editing)
										activeTextFieldRect = field;

									currentYOffset += rowH;
									break;
								}

								rectPos.w = currentYOffset + (textHeight * 2) + (textPadding * 3);
								DrawUtils::fillRectangle(rectPos, moduleColor, backgroundAlpha);

								// Label
								{
									char name[0x21];
									sprintf_s(name, 0x21, "%s:", setting->name);
									if (name[0] != 0)
										name[0] = toupper(name[0]);

									std::string elTexto = name;
									windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&elTexto, textSize) + 5);
									DrawUtils::drawText(textPos, &elTexto, MC_Color(1.0f, 1.0f, 1.0f), textSize);
								}

								// Input field
								{
									vec4_t field = vec4_t(
										currentXOffset + textPadding + 5,
										textPos.y + textHeight + textPadding,
										xEnd - textPadding,
										textPos.y + (textHeight * 2) + textPadding);

									const bool editing = (activeTextSetting == setting);
									std::string value;
									if (editing)
										value = textEditBuffer;
									else if (setting->value != nullptr && setting->value->text != nullptr)
										value = *setting->value->text;

									if (value.empty() && !editing)
										value = "(empty)";

									windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&value, textSize) + 10);
									DrawUtils::drawRectangle(field, MC_Color(1.0f, 1.0f, 1.0f), editing ? 1.0f : 0.8f, 0.5f);

									renderTextFieldValue(field, value, editing);

									if (field.contains(&hitPos) && shouldToggleLeftClick && !ourWindow->isInAnimation) {
										shouldToggleLeftClick = false;
										if (!editing) {
											commitActiveTextSetting();
											activeTextSetting = setting;
											textEditBuffer = (setting->value != nullptr && setting->value->text != nullptr) ? *setting->value->text : "";
											textEditResetCursor();
										}
									}

									if (editing)
										activeTextFieldRect = field;
								}

								currentYOffset += (textHeight * 2) + (textPadding * 3);
							} break;
							default: {
								char alc[100];
								sprintf_s(alc, 100, "Not implemented (%s)", setting->name);
								std::string elTexto = alc;
								// Adjust window size if our text is too  t h i c c
								windowSize->x = fmax(windowSize->x, DrawUtils::getTextWidth(&elTexto, textSize) + 5 /* because we add 5 to text padding*/);

								DrawUtils::drawText(textPos, &elTexto, MC_Color(1.0f, 1.0f, 1.0f), textSize);
								currentYOffset += textHeight + (textPadding * 2);
							} break;
							}
						}

						// Always the last row of an expanded module. The value is
						// read from getKeybind()/getKeybindMods(), so bindings made
						// with .bind (or an old config) appear here immediately.
						{
							const float rowH = textHeight + (textPadding * 2);
							vec4_t keybindRect = vec4_t(currentXOffset, currentYOffset, xEnd, currentYOffset + rowH);
							DrawUtils::fillRectangle(keybindRect, moduleColor, backgroundAlpha);

							std::string keybindLabel = "Keybind";
							vec2_t keybindLabelPos = vec2_t(
							    currentXOffset + textPadding + 5, currentYOffset + textPadding);
							DrawUtils::drawText(keybindLabelPos, &keybindLabel, MC_Color(1.f, 1.f, 1.f), textSize);
							const float labelWidth = DrawUtils::getTextWidth(&keybindLabel, textSize);

							const bool capturing = keybindCaptureModule == mod;
							std::string keybindValue = capturing ? "Press key..." : mod->getKeybindDisplayName();
							windowSize->x = fmax(windowSize->x,
							                     labelWidth + DrawUtils::getTextWidth(&keybindValue, textSize) + 30.f);

							vec4_t field = vec4_t(
							    keybindLabelPos.x + labelWidth + 8.f,
							    keybindLabelPos.y - 1.f,
							    xEnd - textPadding,
							    keybindLabelPos.y + textHeight - 1.f);
							DrawUtils::drawRectangle(field,
							                         capturing ? selectedModuleColor : MC_Color(140, 165, 200),
							                         1.f, capturing ? 1.f : 0.6f);
							DrawUtils::drawText(
							    vec2_t(field.x + textPadding, field.y + textPadding),
							    &keybindValue,
							    capturing ? MC_Color(210, 228, 255)
							              : (mod->getKeybind() == 0 ? MC_Color(150, 160, 175)
							                                        : MC_Color(1.f, 1.f, 1.f)),
							    textSize);

							if (keybindRect.contains(&hitPos) && shouldToggleLeftClick && !ourWindow->isInAnimation) {
								shouldToggleLeftClick = false;
								if (capturing) {
									mod->setKeybind(0, 0);
									cancelKeybindCapture();
								} else {
									commitActiveTextSetting();
									keybindCaptureModule = mod;
								}
							}

							if (keybindCaptureModule == mod)
								activeKeybindRect = keybindRect;

							currentYOffset += rowH;
						}
						float endYOffset = currentYOffset;
						if (endYOffset - startYOffset > textHeight + 1) {
							startYOffset += textPadding;
							endYOffset -= textPadding;
							DrawUtils::setColor(1, 1, 1, 1);
							DrawUtils::drawLine(vec2_t(currentXOffset + 2, startYOffset), vec2_t(currentXOffset + 2, endYOffset), 0.5f);
						}
					}
				} else
					currentYOffset += textHeight + (textPadding * 2);
			}
		}

		DrawUtils::clearClipRect();

		// The list was drawn shifted by -scrollY, so add it back to recover the
		// real content height and clamp the scroll range to it.
		const float scrolledBy = ourWindow->isInAnimation ? 0.f : ourWindow->scrollY;
		const float contentHeight = (currentYOffset + scrolledBy) - contentTop;
		const float viewHeight = viewBottom - contentTop;
		const float maxScroll = fmaxf(0.f, contentHeight - viewHeight);

		if (ourWindow->scrollY < 0.f)
			ourWindow->scrollY = 0.f;
		if (ourWindow->scrollY > maxScroll)
			ourWindow->scrollY = maxScroll;

		// Hover test covers the whole window (header included) down to its real
		// content bottom, so the wheel works wherever the cursor is over this
		// category and is not stolen by a neighbour.
		const float winBottom = fminf(contentTop + contentHeight, g_Data.getGuiData()->heightGame);
		const bool hovered = mousePos.x > xOffset - 2.f && mousePos.x < xEnd + 2.f &&
		                     mousePos.y > categoryHeaderYOffset && mousePos.y < winBottom;

		const int wheelDir = scrollingDirection;
		if (hovered && maxScroll > 0.f && wheelDir != 0) {
			ourWindow->scrollY += wheelDir * SCROLL_STEP;
			scrollingDirection = 0;

			if (ourWindow->scrollY < 0.f)
				ourWindow->scrollY = 0.f;
			if (ourWindow->scrollY > maxScroll)
				ourWindow->scrollY = maxScroll;
		}

		// Thin scrollbar so it is obvious when there is more content below.
		if (maxScroll > 0.f) {
			const float trackX = xEnd - 1.f;
			const float thumbHeight = fmaxf(6.f, viewHeight * (viewHeight / contentHeight));
			const float thumbY = contentTop + (viewHeight - thumbHeight) * (ourWindow->scrollY / maxScroll);

			DrawUtils::setColor(1.f, 1.f, 1.f, 0.25f);
			DrawUtils::drawLine(vec2_t(trackX, contentTop), vec2_t(trackX, viewBottom), 0.5f);
			DrawUtils::setColor(1.f, 1.f, 1.f, 0.7f);
			DrawUtils::drawLine(vec2_t(trackX, thumbY), vec2_t(trackX, thumbY + thumbHeight), 1.f);
		}
	}
	DrawUtils::flush();
	// Draw Category Header
	{
		vec2_t textPos = vec2_t(
			currentXOffset + textPadding,
			categoryHeaderYOffset + textPadding);
		vec4_t rectPos = vec4_t(
			currentXOffset - categoryMargin,
			categoryHeaderYOffset - categoryMargin,
			currentXOffset + windowSize->x + paddingRight + categoryMargin,
			categoryHeaderYOffset + textHeight + (textPadding * 2));

		// Extend Logic
		{
			if (rectPos.contains(&mousePos) && shouldToggleRightClick && !isDragging) {
				shouldToggleRightClick = false;
				ourWindow->isExtended = !ourWindow->isExtended;
				if (ourWindow->isExtended && ourWindow->animation == 0)
					ourWindow->animation = 0.2f;
				else if (!ourWindow->isExtended && ourWindow->animation == 1)
					ourWindow->animation = 0;
				ourWindow->isInAnimation = true;

				for (auto& mod : moduleList) {
					std::shared_ptr<ClickModule> clickMod = getClickModule(ourWindow, mod->getRawModuleName());
					clickMod->isExtended = false;
				}
			}
		}

		// Dragging Logic
		{
			if (isDragging && Utils::getCrcHash(categoryName) == draggedWindow) {  // WE are being dragged
				if (isLeftClickDown) {                                      // Still dragging
					vec2_t diff = vec2_t(mousePos).sub(dragStart);
					ourWindow->pos = ourWindow->pos.add(diff);
					dragStart = mousePos;
				} else {  // Stopped dragging
					isDragging = false;
				}
			} else if (rectPos.contains(&mousePos) && shouldToggleLeftClick) {
				isDragging = true;
				draggedWindow = Utils::getCrcHash(categoryName);
				shouldToggleLeftClick = false;
				dragStart = mousePos;
			}
		}

		// Draw component
		{
			// Draw Text
			std::string textStr = categoryName;
			DrawUtils::drawText(textPos, &textStr, MC_Color(255, 255, 255), textSize);
			DrawUtils::fillRectangle(rectPos, moduleColor, 1.f);
			
			DrawUtils::fillRectangle(vec4_t(rectPos.x, rectPos.w - 1, rectPos.z, rectPos.w), selectedModuleColor, 1 - ourWindow->animation);
			// Draw Dash
			GuiUtils::drawCrossLine(vec2_t(
										currentXOffset + windowSize->x + paddingRight - (crossSize / 2) - 1.f,
										categoryHeaderYOffset + textPadding + (textHeight / 2)),
									MC_Color(255, 255, 255), crossWidth, crossSize, !ourWindow->isExtended);
		}
	}

	// anti idiot
	{
		vec2_t windowSize = g_Data.getClientInstance()->getGuiData()->windowSize;

		if (ourWindow->pos.x + ourWindow->size.x > windowSize.x) {
			ourWindow->pos.x = windowSize.x - ourWindow->size.x;
		}

		if (ourWindow->pos.y + ourWindow->size.y > windowSize.y) {
			ourWindow->pos.y = windowSize.y - ourWindow->size.y;
		}

		ourWindow->pos.x = (float)fmax(0, ourWindow->pos.x);
		ourWindow->pos.y = (float)fmax(0, ourWindow->pos.y);
	}

	moduleList.clear();
	DrawUtils::flush();
}

void ClickGui::render() {
	if (!moduleMgr->isInitialized())
		return;

	if (timesRendered < 10)
		timesRendered++;

	// Fill Background
	{
		DrawUtils::fillRectangle(vec4_t(
									 0,
									 0,
									 g_Data.getClientInstance()->getGuiData()->widthGame,
									 g_Data.getClientInstance()->getGuiData()->heightGame),
								 MC_Color(33, 34, 48), 0.2f);
	}

	// Render all categorys
	renderCategory(Category::COMBAT);
	renderCategory(Category::VISUAL);
	renderCategory(Category::MOVEMENT);
	renderCategory(Category::PLAYER);
	renderCategory(Category::WORLD);
	renderCategory(Category::MISC);

	if (scriptMgr.getNumEnabledScripts() > 0)
		renderCategory(Category::CUSTOM);

	shouldToggleLeftClick = false;
	shouldToggleRightClick = false;
	resetStartPos = false;
	scrollingDirection = 0;  // a wheel notch is consumed by the window under the cursor

	// Browse for a schematic on top of the menu; it is modal, so it is drawn
	// after everything else.
	abRenderSchematicBrowser();

	DrawUtils::flush();
}

void ClickGui::init() { initialised = true; }

bool ClickGui::isEditingText() {
	return activeTextSetting != nullptr;
}

bool ClickGui::isCapturingKeybind() {
	return keybindCaptureModule != nullptr;
}

void ClickGui::onMouseClickUpdate(int key, bool isDown) {
	// While the schematic browser is open it owns the mouse: clicks must not
	// reach the menu underneath the modal.
	if (abSchematicBrowserOpen()) {
		abBrowserClick(key, isDown);
		return;
	}

	switch (key) {
	case 0:  // Left Click
		isLeftClickDown = isDown;
		shouldToggleLeftClick = isDown;
		if (isDown && (activeTextSetting != nullptr || keybindCaptureModule != nullptr)) {
			// Clicking outside an active field commits/cancels it; clicking
			// inside keeps it active. The Keybind row itself is handled by the
			// render pass, which has the same fresh mouse position as the menu.
			vec2_t mousePos = *g_Data.getClientInstance()->getMousePos();
			vec2_t windowSize = g_Data.getClientInstance()->getGuiData()->windowSize;
			vec2_t windowSizeReal = g_Data.getClientInstance()->getGuiData()->windowSizeReal;
			mousePos = mousePos.div(windowSizeReal).mul(windowSize);

			if (keybindCaptureModule != nullptr && !activeKeybindRect.contains(&mousePos))
				cancelKeybindCapture();

			if (activeTextSetting != nullptr) {
				if (!activeTextFieldRect.contains(&mousePos)) {
					commitActiveTextSetting();
				} else {
					const float localX = mousePos.x - (activeTextFieldRect.x + textPadding);
					textEditCursor = textEditCursorFromX(localX);
					textEditAnchor = textEditCursor;
				}
			}
		}
		break;
	case 1:  // Right Click
		isRightClickDown = isDown;
		shouldToggleRightClick = isDown;
		break;
	}
}

void ClickGui::onClose() {
	if (activeTextSetting != nullptr)
		commitActiveTextSetting();
	cancelKeybindCapture();
}

void ClickGui::onWheelScroll(bool direction) {
	if (!direction) {
		scrollingDirection++;
	} else {
		scrollingDirection--;
	}
}

void ClickGui::onKeyUpdate(int key, bool isDown) {
	if (!initialised)
		return;
	static auto clickGuiMod = moduleMgr->getModule<ClickGuiMod>();

	if (!clickGuiMod->isEnabled()) {
		// Keep whatever was typed, but drop the focus when the GUI closes.
		if (activeTextSetting != nullptr)
			commitActiveTextSetting();
		cancelKeybindCapture();
		timesRendered = 0;
		return;
	}

	// The schematic browser is modal: Escape closes the browser (not the whole
	// GUI), and every other key is swallowed.
	if (abSchematicBrowserOpen()) {
		cancelKeybindCapture();
		if (isDown && key == VK_ESCAPE)
			abCloseSchematicBrowser();
		return;
	}

	// A Keybind row consumes every key until a real key is pressed, Escape
	// cancels, or Backspace/Delete clears the binding.
	if (keybindCaptureModule != nullptr) {
		if (isDown) {
			handleKeybindCaptureKey(key);

			const bool gameplayKey = (key >= '0' && key <= '9') ||
			                         (key >= 'A' && key <= 'Z') ||
			                         key == VK_SPACE ||
			                         key == VK_LEFT || key == VK_RIGHT ||
			                         key == VK_UP || key == VK_DOWN ||
			                         key == VK_HOME || key == VK_END ||
			                         key == VK_DELETE || key == VK_BACK;
			if (gameplayKey)
				GameData::setKeyDown(key, false);
		}
		return;
	}

	// Text fields consume every key, including Escape and the GUI keybind, until
	// the field is committed.
	if (activeTextSetting != nullptr) {
		if (isDown) {
			handleTextEditKey(key);

			// Swallow the key so the game does not also act on it (hotbar slot
			// switching, movement, jumping, module binds). Only keys that the
			// game actually uses are touched, so Escape/Enter keep working for
			// the GUI itself.
			const bool gameplayKey = (key >= '0' && key <= '9') ||
			                         (key >= 'A' && key <= 'Z') ||
			                         key == VK_SPACE ||
			                         key == VK_LEFT || key == VK_RIGHT ||
			                         key == VK_UP || key == VK_DOWN ||
			                         key == VK_HOME || key == VK_END ||
			                         key == VK_DELETE || key == VK_BACK;
			if (gameplayKey)
				GameData::setKeyDown(key, false);
		}
		return;
	}

	if (!isDown)
		return;

	if (timesRendered < 10)
		return;
	timesRendered = 0;

	switch (key) {
	case VK_ESCAPE:
		clickGuiMod->setEnabled(false);
		return;
	default:
		if (key == clickGuiMod->getKeybind())
			clickGuiMod->setEnabled(false);
	}
	
}
using json = nlohmann::json;
void ClickGui::onLoadConfig(void* confVoid) {
	savedWindowSettings.clear();
	windowMap.clear();
	json* conf = reinterpret_cast<json*>(confVoid);
	if (conf->contains("ClickGui")) {
		auto obj = conf->at("ClickGui");
		if (obj.is_null())
			return;
		for (int i = 0; i <= (int)Category::CUSTOM /*last category*/; i++) {
			auto catName = ClickGui::catToName((Category)i);
			if (obj.contains(catName)) {
				auto value = obj.at(catName);
				if (value.is_null())
					continue;
				try {
					SavedWindowSettings windowSettings = {};
					windowSettings.name = catName;
					if(value.contains("pos")){
						auto posVal = value.at("pos");
						if(!posVal.is_null() && posVal.contains("x") && posVal["x"].is_number_float() && posVal.contains("y") && posVal["y"].is_number_float()){
							try{
								windowSettings.pos = {posVal["x"].get<float>(), posVal["y"].get<float>()};
							} catch (std::exception e) {}
						}
					}
					if(value.contains("isExtended")){
						auto isExtVal = value.at("isExtended");
						if(!isExtVal.is_null() && isExtVal.is_boolean()){
							try{
								windowSettings.isExtended = isExtVal.get<bool>();
							} catch (std::exception e) {}
						}
					}
					savedWindowSettings[Utils::getCrcHash(catName)] = windowSettings;
				} catch (std::exception e) {
					logF("Config Load Error (ClickGuiMenu): %s", e.what());
				}
			}
		}
	}
}
void ClickGui::onSaveConfig(void* confVoid) {
	json* conf = reinterpret_cast<json*>(confVoid);
	// First update our map
	for(const auto& wind : windowMap){
		savedWindowSettings[wind.first] = {wind.second->pos, wind.second->isExtended, wind.second->name};
	}

	// Save to json
	if (conf->contains("ClickGui"))
		conf->erase("ClickGui");

	json obj = {};

	for(const auto& wind : savedWindowSettings){
		json subObj = {};
		subObj["pos"]["x"] = wind.second.pos.x;
		subObj["pos"]["y"] = wind.second.pos.y;
		subObj["isExtended"] = wind.second.isExtended;
		obj[wind.second.name] = subObj;
	}

	conf->emplace("ClickGui", obj);
}
