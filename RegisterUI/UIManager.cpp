#include "UIManager.h"
#include "FileLogger.h"
#include "Launch.h"
#include "Preview.h"
#include "Theme.h"
#include "Widgets.h"
#include "external/imgui/imgui_internal.h"
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")

using Theme::Px;

namespace {

// The card, in units
const float kCardWidth = 720.0f;
const float kCardPadX = 44.0f;
const float kCardPadY = 40.0f;
const float kButtonHeight = 42.0f;

const Palette& P() { return Theme::Colors(); }

void Title(const char* text) {
    UI::Text(text, Theme::Semibold(), Theme::TextTitle, P().text);
}

void Paragraph(const char* text, float width) {
    UI::Text(text, Theme::Regular(), Theme::TextBody, P().muted, width);
}

void FieldLabel(const char* text) {
    UI::Text(text, Theme::Semibold(), Theme::TextSmall, P().text);
}

void Hint(const char* text, float width = 0.0f) {
    UI::Text(text, Theme::Regular(), Theme::TextSmall, P().muted, width);
}

// One instruction of a numbered sequence. Returns where its text starts, for
// what belongs under it.
float NumberedStep(int number, const char* text, float width) {
    const Palette& p = P();
    const float badge = Px(24), gap = Px(14);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    char label[4];
    snprintf(label, sizeof(label), "%d", number);
    const ImVec2 center(min.x + badge * 0.5f, min.y + badge * 0.5f);
    drawList->AddCircleFilled(center, badge * 0.5f, p.surface);
    const ImVec2 labelSize = UI::Measure(Theme::Semibold(), Theme::TextSmall, label);
    UI::PaintText(drawList, ImVec2(center.x - labelSize.x * 0.5f, center.y - labelSize.y * 0.5f),
                 Theme::Semibold(), Theme::TextSmall, p.surfaceText, label);

    const float textX = min.x + badge + gap;
    const float textWidth = width - badge - gap;
    const ImVec2 textSize = UI::Measure(Theme::Regular(), Theme::TextBody, text, textWidth);
    const float lineHeight = UI::Measure(Theme::Regular(), Theme::TextBody, "A").y;
    const float offset = (badge - lineHeight) * 0.5f;
    UI::PaintText(drawList, ImVec2(textX, min.y + offset), Theme::Regular(), Theme::TextBody, p.text, text, textWidth);
    ImGui::Dummy(ImVec2(width, (std::max)(badge, textSize.y + offset)));
    return textX;
}

// Moves the cursor of the current line to this x.
void StartAt(float x) {
    ImGui::SetCursorScreenPos(ImVec2(x, ImGui::GetCursorScreenPos().y));
}

// Wrapped text with every line centered on centerX.
void CenteredText(const char* text, ImFont* font, float size, ImU32 color, float centerX, float wrapWidth) {
    ImGui::PushFont(font, size);
    ImFont* current = ImGui::GetFont();
    const float pixels = ImGui::GetFontSize();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();

    float height = 0.0f;
    const char* end = text + strlen(text);
    for (const char* line = text; line < end;) {
        const char* lineEnd = current->CalcWordWrapPosition(pixels, line, end, wrapWidth);
        if (lineEnd == line) lineEnd = line + 1; // a word wider than the line
        const float lineWidth = current->CalcTextSizeA(pixels, FLT_MAX, 0.0f, line, lineEnd).x;
        drawList->AddText(current, pixels, ImVec2(std::floor(centerX - lineWidth * 0.5f), std::floor(start.y + height)),
                          color, line, lineEnd);
        height += pixels;
        line = lineEnd;
        while (line < end && (*line == ' ' || *line == '\n')) line++;
    }
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(1.0f, height));
}

// "JBSWY3DPEHPK3PXP" as "JBSW Y3DP EHPK 3PXP": easier to copy by eye.
// Four groups to a line.
std::vector<std::string> GroupedSecret(const std::string& secret) {
    std::vector<std::string> lines;
    std::string line;
    for (size_t i = 0; i < secret.size(); i++) {
        if (i > 0 && i % 16 == 0) {
            lines.push_back(line);
            line.clear();
        } else if (i > 0 && i % 4 == 0) {
            line += ' ';
        }
        line += secret[i];
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

float EaseOut(float t) {
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

template <typename T>
void SafeRelease(T*& object) {
    if (object) {
        object->Release();
        object = nullptr;
    }
}

} // namespace

UIManager::UIManager()
    : m_d3dDevice(nullptr), m_d3dContext(nullptr), m_qrCodeTexture(nullptr) {
}

UIManager::~UIManager() {
    Shutdown();
}

void UIManager::SetD3DDevice(ID3D11Device* device, ID3D11DeviceContext* context) {
    m_d3dDevice = device;
    m_d3dContext = context;
}

bool UIManager::Initialize(const AccountRef& account, float scale, bool dark) {
    m_state.account = account;
    m_state.addMode = Launch::AddMode();
    FileLogger::GetInstance().LogInfo("UIManager initializing for user: " + account.Display() +
        " (" + account.type + ")", "UIManager");

    Theme::Apply(scale, dark);
    return true;
}

void UIManager::Shutdown() {
    // Whatever is still running finishes on its own (BackgroundTask.h)
    m_statusCheck.Abandon();
    m_authenticatorSetup.Abandon();
    m_codeCheck.Abandon();
    m_keyDetection.Abandon();
    m_keySetup.Abandon();
    m_confirm.Abandon();
    ReleaseQRCodeTexture();
}

void UIManager::Go(Screen screen) {
    m_state.screen = screen;
    m_state.screenSince = ImGui::GetTime();
    // The keyboard starts over on a new screen: Enter is its main button,
    // Tab begins at its first control
    ImGui::SetNavCursorVisible(false);
    UI::IgnoreEnterThisFrame();
}

void UIManager::Finish(Outcome outcome) {
    m_state.outcome = outcome;
}

// --- The server's answer about this account -----------------------------------

void UIManager::ShowStatus(const Jobs::StatusResult& status) {
    if (m_state.addMode) {
        ShowAddStatus(status);
        return;
    }
    m_state.mustSetUp = Jobs::MustSetUp(status);
    m_state.daysLeft = status.reached ? status.status.setup_days_left : 0;
    switch (Jobs::Decide(status)) {
    case Decision::Desktop:
        FileLogger::GetInstance().LogInfo("No enrollment needed", "UIManager");
        Finish(Outcome::Desktop);
        break;
    case Decision::SignOut:
        Finish(Outcome::SignOut);
        break;
    case Decision::Unreachable:
        m_state.unreachable = true;
        m_state.nextStatusCheck = ImGui::GetTime() + 6.0;
        if (m_state.screen != Screen::Connect) Go(Screen::Connect);
        break;
    case Decision::Enroll: {
        // Offer what the account's policy allows. A server that does not send
        // the list allows what this screen can set up.
        const std::vector<std::string>& allowed = status.status.allowed_method_types;
        const auto allows = [&allowed](const char* type) {
            return allowed.empty() || std::find(allowed.begin(), allowed.end(), type) != allowed.end();
        };
        m_state.offerAuthenticator = allows("totp");
        m_state.offerYubiKey = allows("yubikey_totp");
        m_state.unreachable = false;
        FileLogger::GetInstance().LogInfo("User needs a second factor - showing the setup", "UIManager");
        Go(Screen::Choose);
        break;
    }
    }
}

// Adding another second factor: offer it only to an account that has one, and
// only after a code of it.
void UIManager::ShowAddStatus(const Jobs::StatusResult& status) {
    FileLogger& log = FileLogger::GetInstance();
    switch (Jobs::DecideAdd(status)) {
    case Jobs::AddDecision::Unreachable:
        m_state.unreachable = true;
        m_state.nextStatusCheck = ImGui::GetTime() + 6.0;
        if (m_state.screen != Screen::Connect) Go(Screen::Connect);
        return;
    case Jobs::AddDecision::NoFactor:
        log.LogInfo("Adding a factor: the account has none yet", "UIManager");
        m_state.unavailable = "Your account doesn’t have a second factor yet. Sign out and sign in again "
                              "to set one up, or ask your administrator.";
        break;
    case Jobs::AddDecision::NotAllowed:
        log.LogInfo("Adding a factor: not allowed for this account", "UIManager");
        m_state.unavailable = status.status.is_locked
            ? "Your account is locked after too many wrong codes. Try again later, or ask your administrator."
            : "Your organization doesn’t let you add second factors yourself. Ask your administrator to add one for you.";
        break;
    case Jobs::AddDecision::Confirm: {
        const std::vector<std::string>& allowed = status.status.allowed_method_types;
        const auto allows = [&allowed](const char* type) {
            return allowed.empty() || std::find(allowed.begin(), allowed.end(), type) != allowed.end();
        };
        m_state.offerAuthenticator = allows("totp");
        m_state.offerYubiKey = allows("yubikey_totp");
        m_state.offerKeyConfirm = status.status.has_yubikey_oath;
        m_state.offerTouchOTP = status.status.has_yubico_otp;
        m_state.unreachable = false;
        m_state.confirm = ConfirmState();
        log.LogInfo("Adding a factor: asking for a code of one the account has", "UIManager");
        Go(Screen::Confirm);
        return;
    }
    }
    m_state.unreachable = false;
    Go(Screen::Unavailable);
}

void UIManager::StartConfirm(bool withKey) {
    ConfirmState& c = m_state.confirm;
    c.error.clear();
    const AccountRef account = m_state.account;
    if (withKey) {
        c.readingKey = true;
        c.waitsForTouch = false;
        m_confirm.Start([account](TaskContext& context) { return Jobs::ConfirmWithYubiKey(account, context); });
    } else {
        c.checking = true;
        const std::string code = c.typingOTP ? c.otp : c.code;
        m_confirm.Start([account, code](TaskContext&) { return Jobs::Confirm(account, code); });
    }
}

void UIManager::BackToChoose() {
    if (m_state.addMode && m_state.enrollmentCodeUsed) {
        // The server took the confirmation's code with the setup that was
        // left: another try needs a new one
        m_state.enrollmentCode.clear();
        m_state.enrollmentCodeUsed = false;
        m_state.confirm = ConfirmState();
        Go(Screen::Confirm);
        return;
    }
    Go(Screen::Choose);
}

void UIManager::AwaitStatus(const BackgroundTask<Jobs::StatusResult>& check) {
    m_statusCheck = check;
    Go(Screen::Connect);
}

void UIManager::StartStatusCheck() {
    const AccountRef account = m_state.account;
    m_statusCheck.Start([account](TaskContext&) { return Jobs::CheckStatus(account); });
}

// --- Authenticator app --------------------------------------------------------

void UIManager::StartAuthenticator() {
    if (m_state.addMode && m_state.enrollmentCodeUsed) {
        BackToChoose();
        return;
    }
    m_state.authenticator = AuthenticatorState();
    m_codeCheck.Abandon();
    ReleaseQRCodeTexture();

    const AccountRef account = m_state.account;
    const std::string enrollmentCode = m_state.enrollmentCode;
    m_state.enrollmentCodeUsed = !enrollmentCode.empty();
    m_authenticatorSetup.Start([account, enrollmentCode](TaskContext&) {
        return Jobs::BeginAuthenticator(account, enrollmentCode);
    });
    FileLogger::GetInstance().LogInfo("User selected the authenticator app", "UIManager");
    Go(Screen::Authenticator);
}

void UIManager::StartCodeCheck() {
    AuthenticatorState& a = m_state.authenticator;
    a.verifying = true;
    a.codeError.clear();

    const AccountRef account = m_state.account;
    const std::string methodId = a.methodId;
    const std::string code = a.code;
    m_codeCheck.Start([account, methodId, code](TaskContext&) { return Jobs::VerifyCode(account, methodId, code); });
}

void UIManager::LeaveAuthenticator() {
    m_authenticatorSetup.Abandon();
    m_codeCheck.Abandon();
    ReleaseQRCodeTexture();
    BackToChoose();
}

// --- YubiKey ------------------------------------------------------------------

void UIManager::StartKeySetup() {
    if (m_state.addMode && m_state.enrollmentCodeUsed) {
        BackToChoose();
        return;
    }
    YubiKeyState& y = m_state.yubiKey;
    y.stage = YubiKeyState::Stage::Working;
    y.step = Jobs::YubiKeyStepRegister;
    y.waitsForTouch = false;
    y.cancelling = false;
    y.error.clear();
    m_keyDetection.Abandon();

    const AccountRef account = m_state.account;
    const std::string name = y.name;
    const bool requireTouch = y.requireTouch;
    const std::string enrollmentCode = m_state.enrollmentCode;
    m_state.enrollmentCodeUsed = !enrollmentCode.empty();
    m_keySetup.Start([account, name, requireTouch, enrollmentCode](TaskContext& context) {
        return Jobs::SetUpYubiKey(account, name, requireTouch, enrollmentCode, context);
    });
}

void UIManager::LeaveYubiKey() {
    m_keyDetection.Abandon();
    BackToChoose();
}

// --- Every frame --------------------------------------------------------------

void UIManager::Update(float /*deltaTime*/) {
    if (m_frozen) return;
    const double now = ImGui::GetTime();

    Jobs::StatusResult status;
    if (m_statusCheck.TryTake(status)) {
        ShowStatus(status);
    } else if (m_state.screen == Screen::Connect && m_state.unreachable && !m_statusCheck.Running() &&
               now >= m_state.nextStatusCheck) {
        // The network often comes up a few seconds after the sign-in
        StartStatusCheck();
    }

    ConfirmState& c = m_state.confirm;
    if (m_confirm.Running()) c.waitsForTouch = m_confirm.NeedsAttention();
    Jobs::ConfirmResult confirmed;
    if (m_confirm.TryTake(confirmed)) {
        c.checking = c.readingKey = c.waitsForTouch = false;
        if (confirmed.ok) {
            m_state.enrollmentCode = confirmed.enrollmentCode;
            m_state.enrollmentCodeUsed = false;
            Go(Screen::Choose);
        } else if (confirmed.noKeyCredential && m_state.offerTouchOTP) {
            // No key with a code to read: the account's other YubiKey types one
            c.typingOTP = true;
            c.error.clear();
            c.focusCode = true;
        } else {
            if (!confirmed.cancelled) c.error = confirmed.error;
            c.code[0] = '\0';
            c.otp[0] = '\0';
            c.focusCode = true;
        }
    }

    AuthenticatorState& a = m_state.authenticator;
    Jobs::AuthenticatorSetup setup;
    if (m_authenticatorSetup.TryTake(setup)) {
        if (setup.ok) {
            a.stage = AuthenticatorState::Stage::Ready;
            a.secret = setup.secret;
            a.methodId = setup.methodId;
            a.focusCode = true;
            // Without the picture, the key is the way to add the account
            if (!LoadQRCodeTexture(setup.qrImage)) a.showSecret = true;
        } else {
            a.stage = AuthenticatorState::Stage::Failed;
            a.loadError = setup.error;
        }
    }

    Jobs::VerifyResult verified;
    if (m_codeCheck.TryTake(verified)) {
        a.verifying = false;
        if (verified.ok) {
            m_state.enrolledWith = EnrolledWith::Authenticator;
            ReleaseQRCodeTexture();
            Go(Screen::Done);
        } else {
            a.codeError = verified.error;
            a.code[0] = '\0';
            a.focusCode = true;
        }
    }

    YubiKeyState& y = m_state.yubiKey;
    const bool watchesForKey = m_state.screen == Screen::YubiKey &&
        (y.stage == YubiKeyState::Stage::Insert || y.stage == YubiKeyState::Stage::Options);
    bool present = false;
    if (m_keyDetection.TryTake(present)) {
        if (watchesForKey) {
            // Plugged in: go on. Pulled out again: back to asking for it.
            y.stage = present ? YubiKeyState::Stage::Options : YubiKeyState::Stage::Insert;
        }
        y.nextDetection = now + 1.0;
    } else if (watchesForKey && !m_keyDetection.Running() && now >= y.nextDetection) {
        m_keyDetection.Start([](TaskContext&) { return Jobs::DetectYubiKey(); });
    }

    if (m_keySetup.Running()) {
        y.step = m_keySetup.Progress();
        y.waitsForTouch = m_keySetup.NeedsAttention();
    }
    Jobs::YubiKeyResult programmed;
    if (m_keySetup.TryTake(programmed)) {
        y.waitsForTouch = false;
        y.cancelling = false;
        if (programmed.ok) {
            m_state.enrolledWith = y.requireTouch ? EnrolledWith::YubiKeyWithTouch : EnrolledWith::YubiKey;
            Go(Screen::Done);
        } else if (programmed.cancelled) {
            y.stage = YubiKeyState::Stage::Options;
        } else {
            y.stage = YubiKeyState::Stage::Failed;
            y.step = programmed.failedStep;
            y.error = programmed.error;
        }
    }
}

void UIManager::Render() {
    const Palette& p = P();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::Begin("DoubleCheck", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);

    // The card is as high as its screen needs
    float cardHeight = 500.0f;
    switch (m_state.screen) {
    case Screen::Connect:
        cardHeight = m_state.unreachable ? 300.0f : 190.0f;
        break;
    case Screen::Confirm:
        cardHeight = 340.0f + (m_state.offerKeyConfirm || m_state.offerTouchOTP ? 40.0f : 0.0f);
        break;
    case Screen::Unavailable:
        cardHeight = 290.0f;
        break;
    case Screen::Choose:
        cardHeight = 250.0f + (m_state.offerAuthenticator ? 108.0f : 0.0f) + (m_state.offerYubiKey ? 108.0f : 0.0f);
        if (!m_state.offerAuthenticator && !m_state.offerYubiKey) cardHeight = 300.0f;
        if (!m_state.addMode && (m_state.mustSetUp || m_state.daysLeft > 0)) cardHeight += 32.0f;
        break;
    case Screen::Authenticator:
        cardHeight = m_state.authenticator.stage == AuthenticatorState::Stage::Ready ? 500.0f : 300.0f;
        break;
    case Screen::YubiKey:
        cardHeight = m_state.yubiKey.stage == YubiKeyState::Stage::Insert ? 350.0f : 480.0f;
        break;
    case Screen::Done:
        cardHeight = 420.0f;
        break;
    }

    const ImVec2 cardSize(Px(kCardWidth), Px(cardHeight));
    const float header = Px(88);
    ImVec2 cardMin(std::floor(viewport->Pos.x + (viewport->Size.x - cardSize.x) * 0.5f),
                   std::floor(viewport->Pos.y + (viewport->Size.y - cardSize.y) * 0.5f));
    if (cardMin.y < viewport->Pos.y + header) cardMin.y = viewport->Pos.y + header;
    const ImVec2 cardMax(cardMin.x + cardSize.x, cardMin.y + cardSize.y);

    RenderBackdrop(viewport->Size, cardMin, cardMax);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    UI::DrawShadow(drawList, cardMin, cardMax, Px(16));
    drawList->AddRectFilled(cardMin, cardMax, p.card, Px(16));
    if (Theme::IsDark()) drawList->AddRect(cardMin, cardMax, p.line, Px(16), 0, Px(1));

    m_contentMin = ImVec2(cardMin.x + Px(kCardPadX), cardMin.y + Px(kCardPadY));
    m_contentSize = ImVec2(cardSize.x - Px(kCardPadX) * 2, cardSize.y - Px(kCardPadY) * 2);

    // Distances between items are written out (UI::Space)
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::SetCursorScreenPos(m_contentMin);
    ImGui::BeginGroup();
    switch (m_state.screen) {
    case Screen::Connect:       RenderConnectScreen(); break;
    case Screen::Confirm:       RenderConfirmScreen(); break;
    case Screen::Unavailable:   RenderUnavailableScreen(); break;
    case Screen::Choose:        RenderChooseScreen(); break;
    case Screen::Authenticator: RenderAuthenticatorScreen(); break;
    case Screen::YubiKey:       RenderYubiKeyScreen(); break;
    case Screen::Done:          RenderDoneScreen(); break;
    }
    ImGui::EndGroup();
    ImGui::PopStyleVar();

    ImGui::End();
}

void UIManager::RenderBackdrop(ImVec2 viewportSize, ImVec2 cardMin, ImVec2 cardMax) {
    const Palette& p = P();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;

    // The mark, large and quiet, running off the lower right corner
    const float markSize = viewportSize.y * 1.3f;
    UI::DrawMark(drawList, ImVec2(origin.x + viewportSize.x - markSize * 0.66f, origin.y + viewportSize.y - markSize * 0.64f),
                 markSize, p.backdropMark, p.backdropMark);

    // Whose screen this is, and for which account
    const float markHeight = Px(40);
    const ImVec2 markMin(origin.x + Px(30), origin.y + Px(24));
    UI::DrawMark(drawList, markMin, markHeight, p.onBackdrop, p.brass);
    const ImVec2 nameSize = UI::Measure(Theme::Semibold(), Theme::TextLead, "DoubleCheck");
    UI::PaintText(drawList, ImVec2(markMin.x + markHeight - Px(2), markMin.y + (markHeight - nameSize.y) * 0.5f),
                 Theme::Semibold(), Theme::TextLead, p.onBackdrop, "DoubleCheck");

    const std::string account = "Signed in as " + m_state.account.Display();
    const ImVec2 accountSize = UI::Measure(Theme::Regular(), Theme::TextSmall, account.c_str());
    UI::PaintText(drawList, ImVec2(origin.x + viewportSize.x - Px(36) - accountSize.x, markMin.y + (markHeight - accountSize.y) * 0.5f),
                 Theme::Regular(), Theme::TextSmall, p.onBackdropMuted, account.c_str());

    // Under the card, if the screen has the room
    const char* help = "Stuck? Your IT administrator can help, or set this up for you.";
    const ImVec2 helpSize = UI::Measure(Theme::Regular(), Theme::TextSmall, help);
    const float helpY = cardMax.y + Px(22);
    if (helpY + helpSize.y + Px(12) < origin.y + viewportSize.y) {
        UI::PaintText(drawList, ImVec2((cardMin.x + cardMax.x - helpSize.x) * 0.5f, helpY),
                     Theme::Regular(), Theme::TextSmall, p.onBackdropMuted, help);
    }
}

bool UIManager::FooterLeft(const char* label, bool quiet, bool enabled) {
    // A quiet button has no outline: its text lines up with the content
    const float inset = quiet ? Px(14) : 0.0f;
    ImGui::SetCursorScreenPos(ImVec2(m_contentMin.x - inset, m_contentMin.y + m_contentSize.y - Px(kButtonHeight)));
    return UI::Button(label, quiet ? UI::ButtonKind::Quiet : UI::ButtonKind::Secondary, enabled);
}

void UIManager::FooterSignOut() {
    if (!FooterLeft("Sign out", true)) return;
    FileLogger::GetInstance().LogInfo("User signs out instead of setting up a second factor", "UIManager");
    Finish(Outcome::Leave);
}

bool UIManager::FooterRight(const char* label, bool enabled) {
    const float width = UI::ButtonWidth(label, UI::ButtonKind::Primary);
    ImGui::SetCursorScreenPos(ImVec2(m_contentMin.x + m_contentSize.x - width, m_contentMin.y + m_contentSize.y - Px(kButtonHeight)));
    return UI::Button(label, UI::ButtonKind::Primary, enabled, true);
}

// --- Screens ------------------------------------------------------------------

void UIManager::RenderConnectScreen() {
    const float width = m_contentSize.x;
    const bool checking = m_statusCheck.Running();

    if (!m_state.unreachable) {
        Title("Checking your account");
        UI::Space(14);
        UI::Busy("Asking the DoubleCheck server what this account needs…");
        return;
    }

    Title("Can’t reach the DoubleCheck server");
    UI::Space(10);
    Paragraph(m_state.addMode
        ? "Adding a second factor needs the DoubleCheck server. Check the network connection. "
          "This screen tries again on its own."
        : m_state.mustSetUp
        ? "Your account needs a second factor before you can use this PC, and setting it up needs the server. "
          "Check the network connection. This screen tries again on its own."
        : "This PC couldn’t find out whether your account needs a second factor. "
          "Check the network connection. This screen tries again on its own.", width);
    UI::Space(18);
    if (checking) UI::Busy("Trying again…");

    if (m_state.mustSetUp) {
        FooterSignOut();
    } else if (FooterLeft(m_state.addMode ? "Close" : "Continue to desktop", true)) {
        FileLogger::GetInstance().LogInfo("User continued without an answer from the server", "UIManager");
        Finish(Outcome::Desktop);
        return;
    }
    if (FooterRight("Try again", !checking)) StartStatusCheck();
}

void UIManager::RenderConfirmScreen() {
    const Palette& p = P();
    ConfirmState& c = m_state.confirm;
    const float width = m_contentSize.x;
    const bool busy = c.checking || c.readingKey;

    const bool offerKey = m_state.offerKeyConfirm || m_state.offerTouchOTP;
    Title("First, confirm it’s you");
    UI::Space(10);
    Paragraph(c.typingOTP
        ? "Plug in your YubiKey and touch it. It types a code into this field."
        : offerKey
        ? "Enter a code from your authenticator app, or use your YubiKey, as when you sign in."
        : "Enter a code from your authenticator app, as when you sign in.", Px(580));
    UI::Space(24);

    const bool takeFocus = c.focusCode && !busy;
    c.focusCode = false;
    const bool entered = c.typingOTP
        ? UI::KeyOTPField("##otp", c.otp, sizeof(c.otp), width, !busy, takeFocus)
        : UI::CodeInput("##confirm", c.code, 6, !c.error.empty() && c.code[0] == '\0', !busy, takeFocus);
    UI::Space(10);
    if (c.checking) {
        UI::Busy("Checking the code…");
    } else if (c.readingKey) {
        UI::Busy(c.waitsForTouch ? "Touch your YubiKey. It is blinking." : "Reading your YubiKey…");
    } else if (!c.error.empty()) {
        UI::Text(c.error.c_str(), Theme::Regular(), Theme::TextSmall, p.fail, width);
    }
    if (c.typingOTP && !busy) {
        UI::Space(14);
        if (UI::Link("Type a 6-digit code instead")) {
            c = ConfirmState();
        }
    } else if (offerKey && !busy) {
        UI::Space(14);
        if (UI::Link("Use my YubiKey instead")) {
            c.error.clear();
            if (m_state.offerKeyConfirm) {
                StartConfirm(true); // falls back to the typed code if no key has one to read
            } else {
                c.typingOTP = true;
                c.focusCode = true;
            }
        }
    }

    // A Yubico OTP has 32 to 64 characters, usually 44
    const bool complete = c.typingOTP ? strlen(c.otp) >= 32 : strlen(c.code) == 6;
    bool check = entered && complete && !busy;
    if (!busy && !ImGui::IsAnyItemActive() && !GImGui->NavCursorVisible) c.focusCode = true;

    if (c.readingKey) {
        if (FooterLeft("Cancel")) m_confirm.Cancel();
        return;
    }
    if (FooterLeft("Close", true, !c.checking)) {
        FileLogger::GetInstance().LogInfo("User closed without adding a factor", "UIManager");
        Finish(Outcome::Desktop);
        return;
    }
    if (FooterRight("Continue", complete && !busy)) check = true;
    if (check && !busy) StartConfirm(false);
}

void UIManager::RenderUnavailableScreen() {
    Title("You can’t add a second factor here");
    UI::Space(10);
    Paragraph(m_state.unavailable.c_str(), Px(580));
    if (FooterRight("Close")) Finish(Outcome::Desktop);
}

void UIManager::RenderChooseScreen() {
    const float width = m_contentSize.x;

    const bool nothingToChoose = !m_state.offerAuthenticator && !m_state.offerYubiKey;

    Title(m_state.addMode ? "Add another second factor" : "Add a second step to your sign-in");
    UI::Space(10);
    Paragraph(m_state.addMode
        ? (nothingToChoose
            ? "You can sign in with any of your second factors."
            : "You can sign in with any of your second factors. Choose what you want to add.")
        : nothingToChoose
        ? "Your organization protects this PC with DoubleCheck: after your password, Windows asks "
          "for a second proof that it’s you."
        : "Your organization protects this PC with DoubleCheck: after your password, Windows asks "
          "for a second proof that it’s you. Choose what you want to use for that.", Px(580));
    if (!m_state.addMode && (m_state.mustSetUp || m_state.daysLeft > 0)) {
        // What happens without it: the button at the bottom says the rest
        const std::string limit = m_state.mustSetUp
            ? "You need this before you can use the PC."
            : m_state.daysLeft == 1 ? "You can put this off for one more day."
                                    : "You can put this off for " + std::to_string(m_state.daysLeft) + " more days.";
        UI::Space(8);
        UI::Text(limit.c_str(), Theme::Semibold(), Theme::TextBody, P().text, Px(580));
    }
    UI::Space(24);

    if (m_state.offerAuthenticator) {
        if (UI::OptionRow("authenticator", UI::Icon::Phone, "Authenticator app",
                "A 6-digit code from an app on your phone, such as Microsoft Authenticator or Google Authenticator.", width)) {
            StartAuthenticator();
        }
        UI::Space(12);
    }
    if (m_state.offerYubiKey) {
        if (UI::OptionRow("yubikey", UI::Icon::YubiKey, "YubiKey",
                "A security key that you plug into this PC. Windows reads the code from it, so there is nothing to type.", width)) {
            m_state.yubiKey = YubiKeyState();
            FileLogger::GetInstance().LogInfo("User selected the YubiKey", "UIManager");
            Go(Screen::YubiKey);
        }
    }
    if (nothingToChoose) {
        UI::Notice("Your organization only allows second factors that can’t be set up on this screen. "
                   "Ask your administrator to set one up for you.", width);
    }

    if (m_state.addMode) {
        if (FooterLeft("Close", true)) {
            FileLogger::GetInstance().LogInfo("User closed without adding a factor", "UIManager");
            Finish(Outcome::Desktop);
        }
        return;
    }
    if (m_state.mustSetUp) {
        FooterSignOut();
    } else if (FooterLeft(nothingToChoose ? "Continue to desktop" : "Set up later", true)) {
        FileLogger::GetInstance().LogInfo("User put the setup off", "UIManager");
        Finish(Outcome::Desktop);
    }
}

void UIManager::RenderAuthenticatorScreen() {
    const Palette& p = P();
    AuthenticatorState& a = m_state.authenticator;
    const float width = m_contentSize.x;

    Title("Set up an authenticator app");
    UI::Space(22);

    if (a.stage == AuthenticatorState::Stage::Loading) {
        UI::Busy("Getting your QR code…");
        if (FooterLeft("Back")) LeaveAuthenticator();
        return;
    }
    if (a.stage == AuthenticatorState::Stage::Failed) {
        UI::Notice(a.loadError.c_str(), width);
        if (FooterLeft("Back")) {
            LeaveAuthenticator();
        } else if (FooterRight("Try again")) {
            StartAuthenticator();
        }
        return;
    }

    // Left: the QR code, on white whatever the theme, so that phones read it
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float tile = Px(216);
    const ImVec2 tileMin = ImGui::GetCursorScreenPos();
    const ImVec2 tileMax(tileMin.x + tile, tileMin.y + tile);
    drawList->AddRectFilled(tileMin, tileMax, IM_COL32_WHITE, Px(12));
    drawList->AddRect(tileMin, tileMax, p.line, Px(12), 0, Px(1));
    if (m_qrCodeTexture) {
        const float inset = Px(8);
        drawList->AddImage(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(m_qrCodeTexture))),
                           ImVec2(tileMin.x + inset, tileMin.y + inset), ImVec2(tileMax.x - inset, tileMax.y - inset));
    } else {
        const char* missing = "The QR code couldn’t be shown. Use the setup key.";
        const float wrap = tile - Px(48);
        const ImVec2 size = UI::Measure(Theme::Regular(), Theme::TextSmall, missing, wrap);
        UI::PaintText(drawList, ImVec2(tileMin.x + Px(24), tileMin.y + (tile - size.y) * 0.5f),
                     Theme::Regular(), Theme::TextSmall, IM_COL32(0x5B, 0x67, 0x63, 255), missing, wrap);
    }

    // Right: what to do, in order
    const float columnX = tileMin.x + tile + Px(32);
    const float columnWidth = width - tile - Px(32);
    ImGui::SetCursorScreenPos(ImVec2(columnX, tileMin.y));
    ImGui::BeginGroup();

    NumberedStep(1, "On your phone, open your authenticator app and add an account.", columnWidth);
    UI::Space(14);

    float textX = NumberedStep(2, m_qrCodeTexture ? "Scan the QR code." : "Choose to type a setup key, and enter this one.", columnWidth);
    UI::Space(4);
    StartAt(textX);
    if (a.showSecret) {
        ImGui::BeginGroup();
        const std::vector<std::string> lines = GroupedSecret(a.secret);
        for (size_t i = 0; i < lines.size(); i++) {
            UI::Text(lines[i].c_str(), Theme::Mono(), Theme::TextBody, p.text);
        }
        if (m_qrCodeTexture) {
            UI::Space(4);
            if (UI::Link("Hide the setup key")) a.showSecret = false;
        }
        ImGui::EndGroup();
    } else if (UI::Link("Can’t scan it? Type a setup key instead")) {
        a.showSecret = true;
    }
    UI::Space(14);

    textX = NumberedStep(3, "Type the 6-digit code that the app shows.", columnWidth);
    UI::Space(10);
    StartAt(textX);
    ImGui::BeginGroup();
    const bool takeFocus = a.focusCode;
    a.focusCode = false;
    const bool entered = UI::CodeInput("##code", a.code, 6, !a.codeError.empty() && a.code[0] == '\0', !a.verifying, takeFocus);
    UI::Space(8);
    if (a.verifying) {
        UI::Busy("Checking the code…");
    } else if (!a.codeError.empty()) {
        UI::Text(a.codeError.c_str(), Theme::Regular(), Theme::TextSmall, p.fail, columnWidth - (textX - columnX));
    }
    ImGui::EndGroup();
    ImGui::EndGroup();

    // The sixth digit sends the code; so do Enter and the button
    const bool complete = strlen(a.code) == 6;
    bool verify = entered && complete && !a.verifying;

    // Whatever is typed on this screen is the code: the keyboard goes back to
    // the boxes after a click elsewhere, unless Tab is moving through the controls
    if (!a.verifying && !ImGui::IsAnyItemActive() && !GImGui->NavCursorVisible) a.focusCode = true;

    // Not while the server may be accepting the code
    if (FooterLeft("Back", false, !a.verifying)) {
        LeaveAuthenticator();
        return;
    }
    if (FooterRight("Verify", complete && !a.verifying)) verify = true;
    if (verify && !a.verifying) StartCodeCheck();
}

void UIManager::RenderYubiKeyScreen() {
    const Palette& p = P();
    YubiKeyState& y = m_state.yubiKey;
    const float width = m_contentSize.x;
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    Title("Set up your YubiKey");
    UI::Space(22);

    switch (y.stage) {
    case YubiKeyState::Stage::Insert: {
        // The key, with a ring that breathes while the PC looks for it
        const float tile = Px(96);
        const ImVec2 tileMin = ImGui::GetCursorScreenPos();
        const ImVec2 center(tileMin.x + tile * 0.5f, tileMin.y + tile * 0.5f);
        const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 2.4f);
        drawList->AddRectFilled(tileMin, ImVec2(tileMin.x + tile, tileMin.y + tile), p.surface, Px(20));
        drawList->AddRect(ImVec2(tileMin.x - Px(4), tileMin.y - Px(4)), ImVec2(tileMin.x + tile + Px(4), tileMin.y + tile + Px(4)),
                          UI::Mix(p.card, p.brass, 0.25f + 0.75f * pulse), Px(24), 0, Px(2));
        UI::DrawIcon(drawList, UI::Icon::YubiKey, center, Px(56), p.surfaceText);

        ImGui::SetCursorScreenPos(ImVec2(tileMin.x + tile + Px(28), tileMin.y + Px(6)));
        ImGui::BeginGroup();
        UI::Text("Plug your YubiKey into this PC", Theme::Semibold(), Theme::TextLead, p.text);
        UI::Space(6);
        Paragraph("Setup goes on by itself as soon as the key is found.", width - tile - Px(28));
        UI::Space(14);
        UI::Busy("Looking for a YubiKey…");
        ImGui::EndGroup();

        if (FooterLeft("Back")) LeaveYubiKey();
        break;
    }

    case YubiKeyState::Stage::Options: {
        UI::Step(UI::StepState::Done, "YubiKey found");
        UI::Space(16);

        FieldLabel("Name");
        UI::Space(6);
        UI::TextField("##name", y.name, sizeof(y.name), Px(340));
        UI::Space(6);
        Hint("Tells your keys apart if you add another one later.");
        UI::Space(18);

        FieldLabel("When you sign in");
        UI::Space(6);
        const char* const automatic[] = {"Read the code by itself", "Fastest. The key only has to be plugged in."};
        const char* const touch[] = {"Wait for my touch", "You touch the key each time, which shows that you are at the PC."};
        const float half = (width - Px(12)) * 0.5f;
        const float height = (std::max)(UI::ChoiceRowHeight(automatic[0], automatic[1], half),
                                        UI::ChoiceRowHeight(touch[0], touch[1], half));
        const ImVec2 row = ImGui::GetCursorScreenPos();
        if (UI::ChoiceRow("automatic", automatic[0], automatic[1], !y.requireTouch, half, height)) y.requireTouch = false;
        ImGui::SetCursorScreenPos(ImVec2(row.x + half + Px(12), row.y));
        if (UI::ChoiceRow("touch", touch[0], touch[1], y.requireTouch, half, height)) y.requireTouch = true;

        if (FooterLeft("Back")) {
            LeaveYubiKey();
        } else if (FooterRight("Set up YubiKey", y.name[0] != '\0')) {
            StartKeySetup();
        }
        break;
    }

    case YubiKeyState::Stage::Working:
    case YubiKeyState::Stage::Failed: {
        const bool failed = y.stage == YubiKeyState::Stage::Failed;
        const char* const labels[Jobs::YubiKeyStepCount] = {
            "Registering the key with DoubleCheck",
            "Writing the credential to the key",
            "Reading a first code from the key",
            "Checking the code",
        };
        for (int step = 0; step < Jobs::YubiKeyStepCount; step++) {
            UI::StepState state = UI::StepState::Pending;
            if (step < y.step) state = UI::StepState::Done;
            else if (step == y.step) state = failed ? UI::StepState::Failed : UI::StepState::Active;
            UI::Step(state, labels[step]);
        }
        UI::Space(16);

        if (failed) {
            UI::Notice(y.error.c_str(), width);
            if (FooterLeft("Back")) {
                LeaveYubiKey();
            } else if (FooterRight("Try again")) {
                if (m_state.addMode && m_state.enrollmentCodeUsed) {
                    BackToChoose(); // a new confirmation first
                } else {
                    // Start over from looking for the key: it may have been pulled out
                    y.stage = YubiKeyState::Stage::Insert;
                    y.nextDetection = 0.0;
                }
            }
        } else if (y.waitsForTouch) {
            // The one thing here that the user has to do
            const float height = Px(76);
            const ImVec2 min = ImGui::GetCursorScreenPos();
            drawList->AddRectFilled(min, ImVec2(min.x + width, min.y + height), p.brassSoft, Px(12));
            const ImVec2 dot(min.x + Px(34), min.y + height * 0.5f);
            const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f);
            drawList->AddCircleFilled(dot, Px(16), UI::Mix(p.brassSoft, p.brass, 0.25f + 0.2f * pulse));
            drawList->AddCircleFilled(dot, Px(7) + Px(2) * pulse, p.brass);
            UI::PaintText(drawList, ImVec2(min.x + Px(68), min.y + Px(15)), Theme::Semibold(), Theme::TextLead, p.text,
                         y.cancelling ? "Stopping…" : "Touch your YubiKey");
            UI::PaintText(drawList, ImVec2(min.x + Px(68), min.y + Px(42)), Theme::Regular(), Theme::TextSmall, p.muted,
                         y.cancelling ? "The key stops blinking in a few seconds." : "It is blinking. Touch its metal contact to go on.");
            ImGui::Dummy(ImVec2(width, height));

            if (!y.cancelling && FooterLeft("Cancel")) {
                y.cancelling = true;
                m_keySetup.Cancel();
            }
        }
        break;
    }
    }
}

void UIManager::RenderDoneScreen() {
    const Palette& p = P();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float centerX = m_contentMin.x + m_contentSize.x * 0.5f;

    // The mark draws itself: the check you had, then the second one you just added
    const float elapsed = static_cast<float>(ImGui::GetTime() - m_state.screenSince);
    const float tile = Px(104);
    const ImVec2 tileMin(std::floor(centerX - tile * 0.5f), m_contentMin.y + Px(14));
    drawList->AddRectFilled(tileMin, ImVec2(tileMin.x + tile, tileMin.y + tile), p.markTile, Px(24));
    UI::DrawMark(drawList, tileMin, tile, p.onMarkTile, p.brass,
                 EaseOut((elapsed - 0.15f) / 0.4f), EaseOut((elapsed - 0.6f) / 0.35f));

    ImGui::SetCursorScreenPos(ImVec2(m_contentMin.x, tileMin.y + tile + Px(30)));
    CenteredText(m_state.addMode ? "Second factor added" : "You’re set up", Theme::Semibold(), Theme::TextTitle, p.text,
                 centerX, m_contentSize.x);
    UI::Space(10);

    const char* next = "From your next sign-in, Windows asks for your second factor after your password.";
    switch (m_state.enrolledWith) {
    case EnrolledWith::Authenticator:
        next = "From your next sign-in, Windows asks for a code from your authenticator app after your password.";
        break;
    case EnrolledWith::YubiKey:
        next = "From your next sign-in, Windows reads a code from your YubiKey after your password. "
               "Have the key plugged in when you sign in.";
        break;
    case EnrolledWith::YubiKeyWithTouch:
        next = "From your next sign-in, Windows asks you to touch your YubiKey after your password. "
               "Have the key plugged in when you sign in.";
        break;
    case EnrolledWith::Nothing:
        break;
    }
    if (m_state.addMode) {
        next = m_state.enrolledWith == EnrolledWith::Authenticator
            ? "You can sign in with a code from this authenticator app, or with the second factors you had."
            : "You can sign in with this YubiKey, or with the second factors you had.";
    }
    CenteredText(next, Theme::Regular(), Theme::TextBody, p.muted, centerX, Px(480));

    const char* label = m_state.addMode ? "Close" : "Continue to desktop";
    const float width = UI::ButtonWidth(label, UI::ButtonKind::Primary);
    ImGui::SetCursorScreenPos(ImVec2(std::floor(centerX - width * 0.5f), m_contentMin.y + m_contentSize.y - Px(kButtonHeight)));
    if (UI::Button(label, UI::ButtonKind::Primary, true, true)) Finish(Outcome::Desktop);
}

// --- QR code ------------------------------------------------------------------

void UIManager::ReleaseQRCodeTexture() {
    SafeRelease(m_qrCodeTexture);
}

bool UIManager::CreateQRCodeTexture(const unsigned char* rgba, unsigned int width, unsigned int height) {
    ReleaseQRCodeTexture();
    if (!m_d3dDevice) return false;

    D3D11_TEXTURE2D_DESC texDesc = {};
    texDesc.Width = width;
    texDesc.Height = height;
    texDesc.MipLevels = 1;
    texDesc.ArraySize = 1;
    texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.Usage = D3D11_USAGE_DEFAULT;
    texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA initData = {};
    initData.pSysMem = rgba;
    initData.SysMemPitch = width * 4;

    ID3D11Texture2D* texture = nullptr;
    if (FAILED(m_d3dDevice->CreateTexture2D(&texDesc, &initData, &texture))) {
        FileLogger::GetInstance().LogError("Failed to create D3D11 texture", "UIManager");
        return false;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Format = texDesc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    const HRESULT hr = m_d3dDevice->CreateShaderResourceView(texture, &srvDesc, &m_qrCodeTexture);
    texture->Release();
    if (FAILED(hr)) {
        FileLogger::GetInstance().LogError("Failed to create shader resource view", "UIManager");
        return false;
    }
    return true;
}

#ifdef _DEBUG
namespace {

// Looks like a QR code and says nothing.
std::vector<unsigned char> PreviewQRCode(unsigned int& side) {
    const int modules = 33, quiet = 3, pixelsPerModule = 7;
    const int total = modules + quiet * 2;
    side = static_cast<unsigned int>(total * pixelsPerModule);

    const auto finder = [](int x, int y, int cornerX, int cornerY, bool& dark) {
        const int dx = x - cornerX, dy = y - cornerY;
        if (dx < -1 || dx > 7 || dy < -1 || dy > 7) return false;
        const int ring = (std::max)(std::abs(dx - 3), std::abs(dy - 3));
        dark = ring == 3 || ring <= 1;
        return true;
    };

    std::vector<unsigned char> pixels(static_cast<size_t>(side) * side * 4, 255);
    unsigned int seed = 20260925;
    for (int y = 0; y < modules; y++) {
        for (int x = 0; x < modules; x++) {
            seed = seed * 1664525u + 1013904223u;
            bool dark = (seed >> 24) & 1;
            if (!finder(x, y, 0, 0, dark) && !finder(x, y, modules - 7, 0, dark)) finder(x, y, 0, modules - 7, dark);
            if (!dark) continue;
            for (int py = 0; py < pixelsPerModule; py++) {
                for (int px = 0; px < pixelsPerModule; px++) {
                    const size_t at = ((static_cast<size_t>(y) + quiet) * pixelsPerModule + py) * side * 4 +
                                      ((static_cast<size_t>(x) + quiet) * pixelsPerModule + px) * 4;
                    pixels[at] = pixels[at + 1] = pixels[at + 2] = 0;
                }
            }
        }
    }
    return pixels;
}

} // namespace
#endif

// Load QR Code PNG from base64 data into DirectX11 texture
bool UIManager::LoadQRCodeTexture(const std::string& base64PngData) {
#ifdef _DEBUG
    if (Preview::Enabled()) {
        unsigned int side = 0;
        const std::vector<unsigned char> pixels = PreviewQRCode(side);
        return CreateQRCodeTexture(pixels.data(), side, side);
    }
#endif

    if (!m_d3dDevice || base64PngData.empty()) {
        FileLogger::GetInstance().LogError("Cannot load QR code: no D3D device or empty data", "UIManager");
        return false;
    }

    // Strip data URL prefix if present (e.g., "data:image/png;base64,")
    const size_t commaPos = base64PngData.find(',');
    const std::string base64Only = commaPos != std::string::npos ? base64PngData.substr(commaPos + 1) : base64PngData;

    std::vector<BYTE> pngData = NetworkService::DecodeBase64(base64Only);
    if (pngData.empty()) {
        FileLogger::GetInstance().LogError("Failed to decode base64 QR code data", "UIManager");
        return false;
    }

    // Decode the PNG with WIC (Windows Imaging Component) to RGBA
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    UINT width = 0, height = 0;
    std::vector<BYTE> pixels;

    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromMemory(pngData.data(), static_cast<DWORD>(pngData.size()));
    if (SUCCEEDED(hr)) hr = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    if (SUCCEEDED(hr)) hr = decoder->GetFrame(0, &frame);
    if (SUCCEEDED(hr)) hr = frame->GetSize(&width, &height);
    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&converter);
    if (SUCCEEDED(hr)) {
        hr = converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeCustom);
    }
    if (SUCCEEDED(hr)) {
        pixels.resize(static_cast<size_t>(width) * height * 4);
        hr = converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data());
    }

    SafeRelease(converter);
    SafeRelease(frame);
    SafeRelease(decoder);
    SafeRelease(stream);
    SafeRelease(factory);

    if (FAILED(hr)) {
        char code[16];
        snprintf(code, sizeof(code), "0x%08lX", static_cast<unsigned long>(hr));
        FileLogger::GetInstance().LogError(std::string("Failed to decode the QR code image: ") + code, "UIManager");
        return false;
    }

    if (!CreateQRCodeTexture(pixels.data(), width, height)) return false;
    FileLogger::GetInstance().LogInfo("QR code texture loaded successfully: " +
        std::to_string(width) + "x" + std::to_string(height), "UIManager");
    return true;
}

// --- Preview ------------------------------------------------------------------

#ifdef _DEBUG
namespace {

const char* const kScenes[] = {
    "connect-checking",
    "connect-unreachable",
    "connect-unreachable-required",
    "choose",
    "choose-days-left",
    "choose-required",
    "choose-nothing-allowed",
    "choose-nothing-allowed-required",
    "authenticator-loading",
    "authenticator",
    "authenticator-setup-key",
    "authenticator-code-refused",
    "authenticator-failed",
    "yubikey-insert",
    "yubikey-options",
    "yubikey-working",
    "yubikey-touch",
    "yubikey-failed",
    "done-authenticator",
    "done-yubikey",
    // Adding another second factor (RegisterUI --add)
    "add-confirm",
    "add-confirm-refused",
    "add-confirm-yubikey-touch",
    "add-confirm-touch-otp",
    "add-unavailable",
    "add-choose",
    "add-done",
};

} // namespace

int UIManager::SceneCount() {
    return IM_ARRAYSIZE(kScenes);
}

const char* UIManager::SceneName(int scene) {
    return kScenes[scene];
}

void UIManager::LeaveScenes() {
    Shutdown();
    ImGui::ClearActiveID();
    const AccountRef account = m_state.account;
    m_state = AppState();
    m_state.account = account;
    m_state.addMode = Launch::AddMode();
    m_frozen = false;
    StartStatusCheck();
    Go(Screen::Connect);
}

void UIManager::ShowScene(int scene) {
    const std::string name = kScenes[scene];
    const auto is = [&name](const char* prefix) { return name.compare(0, strlen(prefix), prefix) == 0; };

    m_frozen = true;
    Shutdown();
    ImGui::ClearActiveID(); // a text field of the last scene would write its text into this one
    const AccountRef account = m_state.account;
    m_state = AppState();
    m_state.account = account;

    AuthenticatorState& a = m_state.authenticator;
    YubiKeyState& y = m_state.yubiKey;
    if (is("add")) {
        m_state.addMode = true;
        m_state.offerKeyConfirm = true;
        ConfirmState& c = m_state.confirm;
        if (name == "add-confirm-refused") c.error = "The code is not valid.";
        if (name == "add-confirm-yubikey-touch") c.readingKey = c.waitsForTouch = true;
        if (name == "add-confirm-touch-otp") {
            m_state.offerTouchOTP = true;
            c.typingOTP = true;
            strcpy_s(c.otp, "cccjgjgkhcbbirdrfdnlnghhfgrtnnlgedjlftrbdeut");
        }
        if (is("add-confirm")) {
            Go(Screen::Confirm);
        } else if (name == "add-unavailable") {
            m_state.unavailable = "Your organization doesn’t let you add second factors yourself. "
                                  "Ask your administrator to add one for you.";
            Go(Screen::Unavailable);
        } else if (name == "add-choose") {
            Go(Screen::Choose);
        } else {
            m_state.enrolledWith = EnrolledWith::Authenticator;
            Go(Screen::Done);
        }
    } else if (is("connect")) {
        m_state.unreachable = is("connect-unreachable");
        m_state.mustSetUp = name == "connect-unreachable-required";
        Go(Screen::Connect);
    } else if (is("choose")) {
        m_state.offerAuthenticator = m_state.offerYubiKey = !is("choose-nothing");
        m_state.mustSetUp = name == "choose-required" || name == "choose-nothing-allowed-required";
        m_state.daysLeft = name == "choose-days-left" ? 3 : 0;
        Go(Screen::Choose);
    } else if (is("authenticator")) {
        a.stage = name == "authenticator-loading" ? AuthenticatorState::Stage::Loading
                : name == "authenticator-failed" ? AuthenticatorState::Stage::Failed
                : AuthenticatorState::Stage::Ready;
        a.loadError = "This PC can’t reach the DoubleCheck server. Check the network connection and try again.";
        a.secret = "JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP";
        a.focusCode = true;
        if (a.stage == AuthenticatorState::Stage::Ready) LoadQRCodeTexture(std::string());
        if (name == "authenticator-setup-key") {
            a.showSecret = true;
            strcpy_s(a.code, "482");
        }
        if (name == "authenticator-code-refused") a.codeError = "That code wasn’t accepted. Wait for the next one and try again.";
        Go(Screen::Authenticator);
    } else if (is("yubikey")) {
        y.stage = name == "yubikey-insert" ? YubiKeyState::Stage::Insert
                : name == "yubikey-options" ? YubiKeyState::Stage::Options
                : name == "yubikey-failed" ? YubiKeyState::Stage::Failed
                : YubiKeyState::Stage::Working;
        y.step = name == "yubikey-working" ? Jobs::YubiKeyStepWrite : Jobs::YubiKeyStepReadCode;
        y.waitsForTouch = name == "yubikey-touch";
        y.requireTouch = y.waitsForTouch;
        y.error = "The YubiKey wasn’t touched in time. Try again and touch the key when it blinks.";
        Go(Screen::YubiKey);
    } else {
        m_state.enrolledWith = name == "done-yubikey" ? EnrolledWith::YubiKey : EnrolledWith::Authenticator;
        Go(Screen::Done);
    }
}
#endif
