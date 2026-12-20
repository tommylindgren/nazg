// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins the offline board (offline/NazgOfflineBoard.h): a saved layout answering as a Vial keyboard, driven through
// the protocol code the loader and the sections use on a real one -- loaded, a key written and read back, the knobs,
// the layout options -- and the file it hands back for saving, with what changed and nothing else.
//
// Registered with CTest:  ctest --test-dir build_VS2022 -C Debug --output-on-failure

#include "adapters/qmk/NazgQmkKeycodeCodec.h"
#include "adapters/via/NazgViaKeymap.h"
#include "adapters/vial/NazgVialDefinition.h"
#include "adapters/vial/NazgVialLoader.h"
#include "adapters/vial/NazgVialSavedLayout.h"
#include "board/NazgSavedLayoutTransfer.h"
#include "adapters/vial/NazgVialProtocol.h"
#include "offline/NazgOfflineBoard.h"
#include "transport/NazgDeviceChannel.h"

#include "TestSupport.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace via  = nazg::via;
namespace vial = nazg::vial;
namespace qmk  = nazg::qmk;

using nazg::Keycode;
using nazg::NamedKey;
using nazg::Task;

namespace
{
    template <typename T>
    T Run(Task<T> task)
    {
        if (!task.IsDone())
            throw std::logic_error("the call did not complete synchronously");
        return task.TakeResult();
    }

    void Run(Task<void> task)
    {
        if (!task.IsDone())
            throw std::logic_error("the call did not complete synchronously");
        task.TakeResult();
    }

    // A channel straight onto a virtual device: no transport, no thread, every reply at once.
    class DirectChannel : public nazg::DeviceChannel
    {
    public:
        explicit DirectChannel(nazg::VirtualDevice& device) : m_Device(device) {}

        Task<std::vector<uint8_t>> Request(std::vector<uint8_t> payload, nazg::ReplyCheck = {}) override
        {
            co_return m_Device.Handle(payload);
        }
        Task<void> Send(std::vector<uint8_t> payload) override
        {
            (void)m_Device.Handle(payload);
            co_return;
        }
        void SetFarewell(std::vector<uint8_t>) override {}

    private:
        nazg::VirtualDevice& m_Device;
    };

    // A board of two by two cells, a knob and a layout option, the way a Vial board's own document says it.
    std::vector<uint8_t> Definition()
    {
        const std::string json = R"({
            "name": "Offline Test", "vendorId": "0x1234", "productId": "0x5678",
            "matrix": { "rows": 2, "cols": 2 },
            "layouts": {
                "labels": ["Extra key"],
                "keymap": [
                    ["0,0", "0,1"],
                    ["1,0", "1,1\\n\\n\\n0,1"],
                    ["0,0\\n\\n\\n\\n\\n\\n\\n\\n\\ne"]
                ]
            }
        })";
        std::string fixed = json;
        // the raw string holds the escapes as written: turn the doubled backslashes into the JSON's own
        for (size_t at; (at = fixed.find("\\\\")) != std::string::npos;)
            fixed.replace(at, 2, "\\");
        return std::vector<uint8_t>(fixed.begin(), fixed.end());
    }

    nazg::SavedLayout Layout()
    {
        nazg::SavedLayout layout;
        layout.uid            = 0x1122334455667788ull;
        layout.vialProtocol   = 6;
        layout.viaProtocol    = 9;
        layout.keycodeVersion = qmk::KeycodeVersion::V0_0_7;
        layout.keymap.assign(2, std::vector<std::vector<std::optional<Keycode>>>(2, std::vector<std::optional<Keycode>>(2)));
        layout.keymap[0][0][0] = Keycode{ NamedKey{ "KC_A" } };
        layout.keymap[0][0][1] = Keycode{ NamedKey{ "KC_B" } };
        layout.keymap[0][1][0] = Keycode{ NamedKey{ "KC_C" } };
        // layer 0's last cell, and layer 1, hold nothing Nazg could read: they must come back as the file had them
        layout.keymap[1][0][0] = Keycode{ NamedKey{ "KC_TRNS" } };
        layout.keymap[1][0][1] = Keycode{ NamedKey{ "KC_NO" } };
        layout.layoutOptions   = 0;
        layout.knobs           = { { { Keycode{ NamedKey{ "KC_VOLU" } }, Keycode{ NamedKey{ "KC_VOLD" } } } }, { {} } };
        layout.macros          = { nazg::via::MacroActions{} };
        return layout;
    }

    void TestLoad()
    {
        std::printf("loaded as a board\n");

        nazg::offline::OfflineBoard board(Definition(), Layout());
        DirectChannel               channel(board);
        vial::Protocol              protocol(channel);

        const auto identity = Run(protocol.Detect());
        Check(identity && identity->keyboardUid == 0x1122334455667788ull && identity->protocolVersion == 6,
              "a Vial board: the file's UID and protocol");

        std::vector<uint8_t> json;
        const nazg::Keyboard keyboard = Run(vial::LoadKeyboard(protocol, &json));
        Check(keyboard.definition.name == "Offline Test" && keyboard.definition.matrixRows == 2 &&
                  keyboard.definition.matrixColumns == 2,
              "its definition, downloaded and inflated as a board's is");
        Check(json == board.DefinitionJson(), "byte for byte");
        Check(keyboard.keymap.Layers() == 2, "two layers");
        Check(keyboard.keymap.At(0, 0, 0) == Keycode{ NamedKey{ "KC_A" } } && keyboard.keymap.At(0, 0, 1) == Keycode{ NamedKey{ "KC_B" } } &&
                  keyboard.keymap.At(0, 1, 0) == Keycode{ NamedKey{ "KC_C" } },
              "its keys");
        Check(keyboard.keymap.At(1, 0, 0) == Keycode{ NamedKey{ "KC_TRNS" } }, "its transparent keys");

        const nazg::BoardReport report = Run(vial::ReadBoardReport(protocol));
        Check(report.isVial && report.vialProtocol == 6 && report.viaProtocol == 9, "reported as Vial 6, on VIA 9");
        Check(report.macroCount == 0 && report.tapDanceCount == 0 && report.comboCount == 0 && report.keyOverrideCount == 0 &&
                  report.altRepeatKeyCount == 0 && !report.hasQmkSettings,
              "with nothing of what it does not serve");

        const vial::UnlockStatus lock = Run(protocol.GetUnlockStatus());
        Check(lock.unlocked && !lock.inProgress && lock.unlockKeys.empty(), "unlocked, with no keys to unlock with");
    }

    void TestWrite()
    {
        std::printf("a key written, and the file handed back\n");

        nazg::offline::OfflineBoard board(Definition(), Layout());
        DirectChannel               channel(board);
        vial::Protocol              protocol(channel);
        Check(!board.IsModified(), "nothing changed on opening");

        const Keycode written = Keycode{ NamedKey{ "KC_Z" } };
        const Keycode stored  = Run(via::WriteKeycode(protocol, 0, 1, 1, written, qmk::KeycodeVersion::V0_0_7));
        Check(stored == written, "written and read back the same");
        Check(board.IsModified(), "and the board is modified");

        const nazg::SavedLayout out = board.ToSavedLayout();
        Check(out.keymap[0][1][1] == std::optional<Keycode>(written), "the file has the new key");
        Check(out.keymap[0][0][0] == std::optional<Keycode>(Keycode{ NamedKey{ "KC_A" } }) &&
                  out.keymap[1][0][1] == std::optional<Keycode>(Keycode{ NamedKey{ "KC_NO" } }),
              "and the others as they were");
        Check(out.macros.size() == 1 && out.uid == Layout().uid, "what the board does not serve is kept");

        board.MarkSaved();
        Check(!board.IsModified(), "saved: not modified any more");

        // Writing what is already there changes nothing.
        (void)Run(via::WriteKeycode(protocol, 0, 1, 1, written, qmk::KeycodeVersion::V0_0_7));
        Check(!board.IsModified(), "the same key written again is no change");

        // The whole buffer, as the loader reads it, shows the same.
        const std::vector<uint8_t> bytes = Run(protocol.GetKeymapBuffer(0, static_cast<uint16_t>(via::KeymapByteCount(2, 2, 2))));
        const nazg::Keymap          map   = via::DecodeKeymap(bytes, 2, 2, 2, qmk::KeycodeVersion::V0_0_7);
        Check(map.At(0, 1, 1) == written && map.At(0, 0, 0) == Keycode{ NamedKey{ "KC_A" } }, "the keymap buffer holds it");

        // Past the matrix: nothing, and no harm.
        Run(protocol.SetKeycode(5, 9, 9, 0x0004));
        Check(!board.IsModified(), "a cell outside the keymap is not written");
    }

    void TestKnobsAndLayout()
    {
        std::printf("knobs and layout options\n");

        nazg::offline::OfflineBoard board(Definition(), Layout());
        DirectChannel               channel(board);
        vial::Protocol              protocol(channel);

        const auto pair = Run(protocol.GetVialEncoder(0, 0));
        Check(qmk::DecodeKeycode(pair.clockwise, qmk::KeycodeVersion::V0_0_7) == Keycode{ NamedKey{ "KC_VOLU" } } &&
                  qmk::DecodeKeycode(pair.counterClockwise, qmk::KeycodeVersion::V0_0_7) == Keycode{ NamedKey{ "KC_VOLD" } },
              "a knob's two turns");

        const uint16_t pageUp = *qmk::EncodeKeycode(Keycode{ NamedKey{ "KC_PGUP" } }, qmk::KeycodeVersion::V0_0_7);
        Run(protocol.SetVialEncoder(1, 0, true, pageUp));
        Check(Run(protocol.GetVialEncoder(1, 0)).clockwise == pageUp, "a turn written and read back");
        const nazg::SavedLayout out = board.ToSavedLayout();
        Check(out.knobs[1][0].clockwise == std::optional<Keycode>(Keycode{ NamedKey{ "KC_PGUP" } }), "and in the file");
        Check(out.knobs[0][0].clockwise == std::optional<Keycode>(Keycode{ NamedKey{ "KC_VOLU" } }) &&
                  out.knobs[0][0].counterClockwise == std::optional<Keycode>(Keycode{ NamedKey{ "KC_VOLD" } }),
              "the other turns as they were");

        Check(Run(protocol.GetKeyboardValue(via::KeyboardValue::LayoutOptions)) == 0, "layout options read");
        Run(protocol.SetKeyboardValue(via::KeyboardValue::LayoutOptions, 1));
        Check(Run(protocol.GetKeyboardValue(via::KeyboardValue::LayoutOptions)) == 1, "written and read back");
        Check(board.ToSavedLayout().layoutOptions == std::optional<uint32_t>(1), "and in the file");
    }

    void TestNotServed()
    {
        std::printf("what it does not serve\n");

        nazg::offline::OfflineBoard board(Definition(), Layout());
        DirectChannel               channel(board);

        std::vector<uint8_t> unknown(32, 0);
        unknown[0] = 0xA0;   // a vendor's own id
        Check(Run(channel.Request(unknown))[0] == 0xFF, "an id nobody handles gets VIA's marker");

        std::vector<uint8_t> value(32, 0);
        value[0] = 0x02;
        value[1] = 0x03;   // the matrix state: the live test reads the computer's keys instead
        Check(Run(channel.Request(value))[0] == 0xFF, "a keyboard value it does not keep is refused");

        std::vector<uint8_t> vialUnknown(32, 0);
        vialUnknown[0] = 0xFE;
        vialUnknown[1] = 0x6B;
        vialUnknown[2] = 7;
        Check(Run(channel.Request(vialUnknown)) == vialUnknown, "a Vial command it does not know is echoed, as Vial does");

        vial::Protocol protocol(channel);
        bool           refused = false;
        try
        {
            (void)Run(protocol.GetTapDance(0));
        }
        catch (const nazg::ProtocolError&)
        {
            refused = true;
        }
        Check(refused, "there is no tap dance to read");
    }

    void TestFileWithDefinition()
    {
        std::printf("a file that holds its keyboard\n");

        // Saved from one offline board, opened as another: nothing but the file.
        nazg::offline::OfflineBoard first(Definition(), Layout());
        DirectChannel               firstChannel(first);
        vial::Protocol              firstProtocol(firstChannel);
        const Keycode               written = Keycode{ NamedKey{ "KC_Z" } };
        (void)Run(via::WriteKeycode(firstProtocol, 0, 1, 1, written, qmk::KeycodeVersion::V0_0_7));

        nazg::SavedLayout out = first.ToSavedLayout();
        out.vendorId          = 0x1234;
        out.productId         = 0x5678;
        const std::string text = vial::WriteSavedLayout(out);
        Check(text.find("\"definition\"") != std::string::npos, "the definition is written, in Nazg's object");

        const nazg::SavedLayout back = vial::ReadSavedLayout(text, qmk::KeycodeVersion::V0_0_7);
        Check(!back.definitionJson.empty(), "and read back");

        nazg::offline::OfflineBoard second(back.definitionJson, back);
        DirectChannel               secondChannel(second);
        vial::Protocol              secondProtocol(secondChannel);
        const nazg::Keyboard        keyboard = Run(vial::LoadKeyboard(secondProtocol));
        Check(keyboard.definition.name == "Offline Test" && keyboard.keymap.At(0, 1, 1) == written,
              "opened with no definition but its own: the board and the key written to the first");
        Check(!second.IsModified(), "and not modified by being opened");

        // A file from vial-gui holds none, and is not given one.
        const std::string plain = vial::WriteSavedLayout(Layout());
        Check(plain.find("definition") == std::string::npos && vial::ReadSavedLayout(plain, qmk::KeycodeVersion::V0_0_7).definitionJson.empty(),
              "a file without one reads without one");

        // Something that is not an object is not taken for one.
        std::string odd = text;
        const size_t at = odd.find("\"definition\":{");
        odd.replace(at, std::string("\"definition\":").size(), "\"definition\":[1,2],\"zz\":");
        Check(vial::ReadSavedLayout(odd, qmk::KeycodeVersion::V0_0_7).definitionJson.empty(), "a definition that is not an object is ignored");
    }

    // Save to file... on a connected board reads it as a board, and Load from file... compares with that: the offline
    // board must give both the same contents as a keyboard that held the file.
    void TestReadAsBoard()
    {
        std::printf("read as a board, as Save and Load read one\n");

        nazg::offline::OfflineBoard board(Definition(), Layout());
        DirectChannel               channel(board);
        vial::Protocol              protocol(channel);
        nazg::Keyboard              keyboard = Run(vial::LoadKeyboard(protocol));
        keyboard.report                      = Run(vial::ReadBoardReport(protocol));   // as the app's load fills it

        const nazg::BoardContents contents = Run(nazg::ReadBoardContents(protocol, keyboard, 0x1234, 0x5678));
        Check(contents.layout.uid == Layout().uid && contents.layout.vialProtocol == 6, "its UID and protocol");
        Check(contents.layout.keymap.size() == 2 && contents.layout.keymap[0][0][1] == std::optional<Keycode>(Keycode{ NamedKey{ "KC_B" } }),
              "its keymap");
        Check(contents.layout.macros.empty() && contents.layout.tapDances.empty() && contents.layout.qmkSettings.empty(),
              "and none of what it does not serve");

        // The file read from the board changes nothing on it.
        const nazg::LayoutChanges changes = nazg::CompareWithBoard(contents, contents.layout, keyboard);
        Check(changes.IsEmpty(), "compared with itself: no change");
    }

    // A file whose colours are only a LED map -- what Import LED map... makes of one that had none -- is saved with a
    // palette and a table beside it, which is what the file format reads colours from.
    void TestMapOnlyColours()
    {
        std::printf("a file with only a LED map for its colours\n");

        nazg::SavedLayout layout = Layout();
        layout.layerColours.emplace();
        layout.layerColours->ledMatrix = { { 0, 1 }, { 2, 3 } };
        layout.layerColours->ledFlags  = { 4, 4, 4, 4 };

        nazg::offline::OfflineBoard board(Definition(), layout);
        const nazg::SavedLayout     out = board.ToSavedLayout();
        Check(out.layerColours && out.layerColours->palette.size() == 16 && out.layerColours->table.size() == 2 &&
                  out.layerColours->table[0].size() == 4,
              "saved with the firmware's palette and a table of every layer, every LED dark");
        Check(out.layerColours && out.layerColours->ledMatrix == layout.layerColours->ledMatrix &&
                  out.layerColours->ledFlags == layout.layerColours->ledFlags,
              "and the map it was given");

        const nazg::SavedLayout back = vial::ReadSavedLayout(vial::WriteSavedLayout(out), qmk::KeycodeVersion::V0_0_7);
        Check(back.layerColours.has_value(), "and the file written from it reads back with its colours");
    }

    void TestRefusedFiles()
    {
        std::printf("files that do not belong\n");

        const auto refuses = [](const nazg::SavedLayout& layout, const char* wanted)
        {
            try
            {
                nazg::offline::OfflineBoard board(Definition(), layout);
            }
            catch (const std::runtime_error& failure)
            {
                return std::string(failure.what()).find(wanted) != std::string::npos;
            }
            return false;
        };

        nazg::SavedLayout viaBoard = Layout();
        viaBoard.uid.reset();
        Check(refuses(viaBoard, "VIA board"), "a file from a VIA board says so");

        nazg::SavedLayout empty = Layout();
        empty.keymap.clear();
        Check(refuses(empty, "no keymap"), "a file with no keymap");

        nazg::SavedLayout wider = Layout();
        for (auto& layer : wider.keymap)
            for (auto& row : layer)
                row.push_back(std::nullopt);
        Check(refuses(wider, "another keyboard's"), "a keymap of another matrix says whose it is");

        nazg::SavedLayout many = Layout();
        const auto firstLayer = many.keymap[0];
        many.keymap.assign(40, firstLayer);
        Check(refuses(many, "40 layers"), "more layers than a board holds");

        bool refusesDefinition = false;
        try
        {
            nazg::offline::OfflineBoard board(std::vector<uint8_t>{ '{', '}' }, Layout());
        }
        catch (const std::exception&)
        {
            refusesDefinition = true;
        }
        Check(refusesDefinition, "a definition that is not one");
    }
}

int main()
{
    ConfigureCrtReporting();

    TestLoad();
    TestWrite();
    TestKnobsAndLayout();
    TestNotServed();
    TestFileWithDefinition();
    TestReadAsBoard();
    TestMapOnlyColours();
    TestRefusedFiles();

    return TestResult();
}
