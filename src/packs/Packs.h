// Packs.h : Data types and loader for JSON block packs, value types, SDK dependencies & helper headers
#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

#pragma region Data Types

enum class BlockKind
{
    Hat,       // Top entry cap (like "On launch") -- rounded top, no top socket
    Statement, // 1-line command block
    Container, // Expandable C-shaped / E-shaped block with 1+ branches
    Cap,       // Terminal statement (return, break, continue) -- no bottom tab
    Reporter   // Movable typed value/expression pill snapped into ArgumentSlots
};

// Semantic C++ value category used for shape rendering & drag-and-drop socket type safety
enum class ValueType
{
    Any,
    Comparable,
    Number,
    Bool,
    String,
    Color,
    Vector2,
    Vector3,
    Rect,
    Struct,
    Resource,
    List
};

enum class NumericKind
{
    None,
    Int,
    Float,
    Double
};

enum class EditorMode
{
    Easy,
    Real
};

enum class FieldKind
{
    Text,
    Number,
    Variable,
    Dropdown,
    Code
};

struct DropdownOption
{
    std::string label;
    std::string value;
    SDL_Color   swatch{};
    bool        hasSwatch = false;
};

struct FieldSpec
{
    FieldKind                   kind = FieldKind::Text;
    std::string                 label;
    std::string                 preset;
    std::string                 suggest;
    ValueType                   valueType = ValueType::Any;
    NumericKind                 numericKind = NumericKind::None;
    std::string                 typeName;
    bool                        acceptsReporter = true;
    bool                        declaresVar = false;
    bool                        declaresFunc = false;
    bool                        declaresType = false;
    std::vector<DropdownOption> options;
};

struct SdkSpec
{
    std::string id;
    std::string displayName;
    std::string verifyHeader;
    std::string verifyLib;
    std::string githubRepo;
    std::string urlPattern;
    std::string assetContains;
    std::string assetExt;
    std::string fallbackUrl;
};

struct HelperFileSpec
{
    std::string filename;
    std::string content;
};

struct BlockPack
{
    std::string                 id;
    std::string                 name;
    std::string                 version;
    std::string                 description;
    int                         order = 100;
    bool                        windowedApp = false;
    std::vector<SdkSpec>        requiredSdks;
    std::vector<HelperFileSpec> helperFiles;
    std::vector<std::string>    includes;
    std::vector<std::string>    linkFlagsWindows;
    std::vector<std::string>    linkFlagsWeb;
};

struct BlockTemplate
{
    std::string              id;
    std::string              packId;
    std::string              category;
    std::string              codeFormat;
    std::string              easyFormat;
    std::string              cppFormat;
    std::vector<std::string> cppHeaderLines;
    std::vector<std::string> cppFooterLines;
    std::vector<std::string> defaultArguments;
    std::vector<FieldSpec>   fields;
    std::string              info;
    std::string              docUrl;
    SDL_Color                color{};
    BlockKind                kind = BlockKind::Statement;
    ValueType                returnType = ValueType::Any;
    NumericKind              returnNumericKind = NumericKind::None;
    std::string              returnTypeName;
    bool                     needsParentheses = false;
    std::string              mutatorKind = "none";
    bool                     easyHidden = false;
    bool                     paletteHidden = false; // Hidden from Blocks sidebar while staying loadable for existing projects/examples
    bool                     isEntry = false;
    bool                     isTopLevel = false;
    bool                     isFunction = false;
    int                      topLevelPriority = 20;
    bool                     emitsCode = true;
    std::string              blockOpen = " {";
    std::string              blockClose = "}";
    int                      order = 100;

    std::string previewLabel;
    SDL_FRect   sidebarRect{};
};

struct PackBuildRequirements
{
    std::vector<std::string>    includes;
    std::vector<std::string>    linkFlagsWindows;
    std::vector<std::string>    linkFlagsWeb;
    std::vector<SdkSpec>        requiredSdks;
    std::vector<HelperFileSpec> helperFiles;
    bool                        windowedApp = false;
};

struct OutdatedPackInfo
{
    std::string filename;
    std::string fullPath;
};

#pragma endregion

#pragma region Public Functions

void        splitFormatParts(const std::string& format, std::vector<std::string>& outStaticParts);
std::string buildBlockCode(const std::string& format, const std::vector<std::string>& arguments);
std::string escapeCppStringLiteral(const std::string& rawText);
std::string buildBlockCodeForCpp(const std::string& format, const std::vector<std::string>& arguments);

bool areValueTypesCompatible(ValueType slotType, const std::string& slotTypeName,
    ValueType reporterType, const std::string& reporterTypeName);

const std::string& getTemplateDisplayFormat(const BlockTemplate& blockTemplate, EditorMode mode);

std::string loadBlockPacks(std::vector<BlockPack>& outPacks, std::vector<BlockTemplate>& outTemplates);

std::vector<OutdatedPackInfo> detectOutdatedDefaultPacks();
bool overwriteOutdatedDefaultPacks(const std::vector<OutdatedPackInfo>& outdatedPacks);

const BlockPack*     findPackById(const std::vector<BlockPack>& packs, const std::string& packId);
const BlockTemplate* findTemplateById(const std::vector<BlockTemplate>& templates, const std::string& templateId);

PackBuildRequirements gatherPackBuildRequirements(const std::vector<BlockPack>& packs,
    const std::vector<std::string>& usedPackIds);

#pragma endregion