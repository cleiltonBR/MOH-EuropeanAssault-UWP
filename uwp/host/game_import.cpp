// European Assault 1943 — importação dos dados do jogo (ver game_import.h)
//
// Implementação C++20 / C++/WinRT, só APIs UWP (Storage/Pickers/Streams)
// + biblioteca padrão. Compila com /std:c++20 /APPCONTAINER.

#include "game_import.h"

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.AccessCache.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ea1943::game_import {

using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Storage;
using namespace winrt::Windows::Storage::Pickers;
using namespace winrt::Windows::Storage::Streams;

namespace {

// Pasta temporária da importação em andamento (irmã de "game").
constexpr wchar_t kStagingFolderName[] = L"game-importing";
constexpr wchar_t kGameFolderName[] = L"game";
constexpr wchar_t kSavesFolderName[] = L"saves";

// Falha de importação com mensagem pronta em PT-BR. Usar exceção
// interna simplifica o fluxo das corrotinas: quem captura reporta a
// mensagem no callback e limpa a pasta temporária, preservando o jogo
// anteriormente importado.
struct ImportFailure {
    std::wstring message;
};

[[noreturn]] void Fail(std::wstring message)
{
    throw ImportFailure{ std::move(message) };
}

void Report(ProgressCallback const& progress, std::wstring message)
{
    if (!progress)
        return;
    try {
        progress(std::move(message));
    } catch (...) {
        // Callback do chamador não pode derrubar a importação.
    }
}

// Uma importação por vez: dois seletores/cópias simultâneos disputando
// a mesma pasta temporária só gerariam erro confuso para o usuário.
std::atomic<bool> g_importing{ false };

struct ImportGuard {
    bool acquired = false;
    ImportGuard() { acquired = !g_importing.exchange(true); }
    ~ImportGuard()
    {
        if (acquired)
            g_importing.store(false);
    }
    ImportGuard(ImportGuard const&) = delete;
    ImportGuard& operator=(ImportGuard const&) = delete;
};

std::wstring ToLower(std::wstring value)
{
    for (wchar_t& c : value)
        c = static_cast<wchar_t>(std::towlower(c));
    return value;
}

bool EqualsIgnoreCase(std::wstring const& a, std::wstring const& b)
{
    return ToLower(a) == ToLower(b);
}

std::wstring LocalFolderPath()
{
    return std::wstring(ApplicationData::Current().LocalFolder().Path().c_str());
}

StorageFolder LocalFolder()
{
    return ApplicationData::Current().LocalFolder();
}

std::wstring HexCode(winrt::hresult code)
{
    wchar_t buffer[16]{};
    swprintf_s(buffer, L"0x%08X", static_cast<unsigned>(code.value));
    return buffer;
}

std::wstring DescribeError(std::exception_ptr error)
{
    try {
        std::rethrow_exception(error);
    } catch (ImportFailure const& failure) {
        return failure.message;
    } catch (winrt::hresult_error const& e) {
        std::wstring message = L"Erro do sistema (" + HexCode(e.code()) + L")";
        if (!e.message().empty())
            message += L": " + std::wstring(e.message().c_str());
        return message;
    } catch (std::filesystem::filesystem_error const& e) {
        return L"Erro de acesso a arquivos: " +
               std::wstring(winrt::to_hstring(e.what()).c_str());
    } catch (std::exception const& e) {
        return L"Erro inesperado: " +
               std::wstring(winrt::to_hstring(e.what()).c_str());
    } catch (...) {
        return L"Erro inesperado durante a importação.";
    }
}

// --- utilidades de Storage -------------------------------------------

IAsyncOperation<StorageFolder> EnsureFolderAsync(StorageFolder parent,
                                                 std::wstring relativePath)
{
    StorageFolder current = parent;
    std::size_t start = 0;
    while (start < relativePath.size()) {
        const std::size_t slash = relativePath.find(L'\\', start);
        const std::wstring part = relativePath.substr(
            start, slash == std::wstring::npos ? std::wstring::npos
                                               : slash - start);
        if (!part.empty() && part != L".")
            current = co_await current.CreateFolderAsync(
                part, CreationCollisionOption::OpenIfExists);
        if (slash == std::wstring::npos)
            break;
        start = slash + 1;
    }
    co_return current;
}

IAsyncOperation<bool> DeleteIfExistsAsync(StorageFolder parent,
                                          std::wstring name)
{
    auto item = co_await parent.TryGetItemAsync(name);
    if (!item)
        co_return false;
    co_await item.DeleteAsync(StorageDeleteOption::PermanentDelete);
    co_return true;
}

// Prepara a pasta temporária vazia. Qualquer resíduo de uma importação
// interrompida (app fechado no meio) é descartado aqui.
IAsyncOperation<StorageFolder> PrepareStagingAsync(StorageFolder local)
{
    co_await DeleteIfExistsAsync(local, kStagingFolderName);
    co_return co_await local.CreateFolderAsync(kStagingFolderName);
}

// Substitui LocalFolder\game pela pasta temporária já validada.
// É o único momento em que o jogo antigo é removido.
IAsyncAction CommitStagingAsync(StorageFolder local,
                                         StorageFolder staging)
{
    co_await DeleteIfExistsAsync(local, kGameFolderName);
    co_await staging.RenameAsync(kGameFolderName);
}

// Limpeza da temporária após falha: se nem limpar der, avisa no
// callback (a próxima importação descarta o resíduo de qualquer forma).
IAsyncAction DiscardStagingAsync(StorageFolder local,
                                          ProgressCallback progress)
{
    try {
        co_await DeleteIfExistsAsync(local, kStagingFolderName);
    } catch (...) {
        Report(progress,
               L"Aviso: não foi possível apagar a pasta temporária da "
               L"importação; ela será descartada na próxima tentativa.");
    }
}

// Lê os 4 primeiros bytes de um arquivo e confere a assinatura "XBEH"
// do executável do Xbox clássico. Retorna "" se válido, ou o motivo
// em PT-BR se não for.
IAsyncOperation<winrt::hstring> CheckXbeSignatureAsync(StorageFile file)
{
    auto stream = co_await file.OpenReadAsync();
    if (stream.Size() < 4)
        co_return L"o arquivo default.xbe é pequeno demais para ser o "
                  L"executável do jogo";
    DataReader reader(stream);
    const std::uint32_t loaded = co_await reader.LoadAsync(4);
    if (loaded < 4)
        co_return L"não foi possível ler o início do default.xbe";
    const char expected[4] = { 'X', 'B', 'E', 'H' };
    for (char c : expected) {
        if (reader.ReadByte() != static_cast<std::uint8_t>(c))
            co_return L"o default.xbe não tem a assinatura XBEH de um "
                      L"executável do Xbox clássico";
    }
    reader.DetachStream();
    co_return L"";
}

// Revalida a pasta temporária já copiada/extraída antes da troca:
// default.xbe válido + DATA presente. Se falhar aqui, o jogo antigo
// continua no lugar.
IAsyncAction ValidateStagingAsync(StorageFolder staging)
{
    auto xbeItem = co_await staging.TryGetItemAsync(L"default.xbe");
    auto xbe = xbeItem ? xbeItem.try_as<StorageFile>() : StorageFile{ nullptr };
    if (!xbe)
        Fail(L"A importação terminou sem o default.xbe; nada foi alterado.");
    const std::wstring problem(
        (co_await CheckXbeSignatureAsync(xbe)).c_str());
    if (!problem.empty())
        Fail(L"O jogo importado não passou na validação final: " + problem +
             L". Nada foi alterado.");
    auto dataItem = co_await staging.TryGetItemAsync(L"DATA");
    if (!dataItem || !dataItem.try_as<StorageFolder>())
        Fail(L"A importação terminou sem a pasta DATA; nada foi alterado.");
}

// Normaliza o primeiro componente do caminho relativo: a raiz do jogo
// fica sempre "default.xbe" e "DATA", mesmo se a origem usar outra
// caixa (DEFAULT.XBE, Data...). O restante dos nomes é preservado.
std::wstring NormalizeRootComponent(std::wstring relativePath)
{
    const std::size_t slash = relativePath.find(L'\\');
    const std::wstring first = relativePath.substr(0, slash);
    std::wstring normalized = first;
    if (EqualsIgnoreCase(first, L"default.xbe"))
        normalized = L"default.xbe";
    else if (EqualsIgnoreCase(first, L"DATA"))
        normalized = L"DATA";
    if (slash == std::wstring::npos)
        return normalized;
    return normalized + relativePath.substr(slash);
}

std::wstring ParentPath(std::wstring const& relativePath)
{
    const std::size_t slash = relativePath.rfind(L'\\');
    return slash == std::wstring::npos ? std::wstring{}
                                       : relativePath.substr(0, slash);
}

std::wstring LeafName(std::wstring const& relativePath)
{
    const std::size_t slash = relativePath.rfind(L'\\');
    return slash == std::wstring::npos ? relativePath
                                       : relativePath.substr(slash + 1);
}

std::wstring FormatCount(std::size_t value)
{
    return std::to_wstring(value);
}

} // namespace

namespace {

// --- importação por pasta --------------------------------------------

struct PendingCopy {
    StorageFile file{ nullptr };
    std::wstring relativePath; // já normalizado na raiz
};

// Enumera recursivamente a pasta escolhida (arquivos e pastas, inclusive
// vazias), com caminhos relativos. Limite de profundidade protege contra
// estrutura absurda/cíclica vinda de mídia estranha.
IAsyncAction EnumerateFolderAsync(StorageFolder folder,
                                  std::wstring relativeBase,
                                  int depth,
                                  std::vector<PendingCopy>& files,
                                  std::vector<std::wstring>& folders)
{
    if (depth > 32)
        Fail(L"A pasta escolhida tem subpastas demais (mais de 32 níveis); "
             L"verifique se é mesmo a pasta do jogo.");
    for (auto const& sub : co_await folder.GetFoldersAsync()) {
        const std::wstring name(sub.Name().c_str());
        const std::wstring relative =
            relativeBase.empty() ? name : relativeBase + L"\\" + name;
        folders.push_back(NormalizeRootComponent(relative));
        co_await EnumerateFolderAsync(sub, relative, depth + 1, files, folders);
    }
    for (auto const& file : co_await folder.GetFilesAsync()) {
        const std::wstring name(file.Name().c_str());
        const std::wstring relative =
            relativeBase.empty() ? name : relativeBase + L"\\" + name;
        files.push_back(PendingCopy{ file, NormalizeRootComponent(relative) });
    }
}

} // namespace

IAsyncOperation<bool> ImportFolder(ProgressCallback progress)
{
    ImportGuard guard;
    if (!guard.acquired) {
        Report(progress, L"Já existe uma importação em andamento; "
                         L"aguarde ela terminar.");
        co_return false;
    }

    // FolderPicker é UI do sistema (no Xbox, a tela do console para
    // escolher a pasta, ex.: num pendrive USB). Exige ao menos um
    // filtro de tipos; "*" aceita qualquer pasta.
    StorageFolder source{ nullptr };
    std::wstring pickerError;
    try {
        FolderPicker picker;
        picker.SuggestedStartLocation(PickerLocationId::ComputerFolder);
        picker.FileTypeFilter().Append(L"*");
        source = co_await picker.PickSingleFolderAsync();
    } catch (...) {
        pickerError = DescribeError(std::current_exception());
    }
    if (!pickerError.empty()) {
        Report(progress, L"Não foi possível abrir o seletor de pasta: " +
                             pickerError);
        co_return false;
    }
    if (!source) {
        Report(progress, L"Importação cancelada: nenhuma pasta foi escolhida.");
        co_return false;
    }

    StorageFolder local{ nullptr };
    bool stagingCreated = false;
    bool commitAttempted = false;
    bool committed = false;
    std::wstring error;
    try {
        local = LocalFolder();
        Report(progress, L"Verificando a pasta escolhida: " +
                             std::wstring(source.Path().c_str()));

        // Não importar de dentro da própria área do app (evita copiar a
        // pasta temporária/destino sobre si mesma).
        const std::wstring sourcePath = ToLower(std::wstring(source.Path().c_str()));
        const std::wstring localPath = ToLower(LocalFolderPath());
        if (!sourcePath.empty() && sourcePath.rfind(localPath, 0) == 0)
            Fail(L"A pasta escolhida fica dentro dos dados do próprio app. "
                 L"Escolha a pasta do jogo na mídia externa (ex.: pendrive).");

        // Validação da origem antes de tocar em qualquer coisa:
        // default.xbe com assinatura XBEH + pasta DATA.
        StorageFile xbe{ nullptr };
        StorageFolder dataFolder{ nullptr };
        for (auto const& file : co_await source.GetFilesAsync()) {
            if (EqualsIgnoreCase(std::wstring(file.Name().c_str()),
                                 L"default.xbe"))
                xbe = file;
        }
        for (auto const& sub : co_await source.GetFoldersAsync()) {
            if (EqualsIgnoreCase(std::wstring(sub.Name().c_str()), L"DATA"))
                dataFolder = sub;
        }
        if (!xbe)
            Fail(L"A pasta escolhida não contém default.xbe. Escolha a pasta "
                 L"raiz do jogo (a que contém default.xbe e a pasta DATA).");
        if (!dataFolder)
            Fail(L"A pasta escolhida não contém a pasta DATA. Escolha a pasta "
                 L"raiz do jogo (a que contém default.xbe e a pasta DATA).");
        const std::wstring problem(
            (co_await CheckXbeSignatureAsync(xbe)).c_str());
        if (!problem.empty())
            Fail(L"Pasta inválida: " + problem + L".");

        std::vector<PendingCopy> files;
        std::vector<std::wstring> folders;
        co_await EnumerateFolderAsync(source, L"", 0, files, folders);

        std::size_t dataFiles = 0;
        std::set<std::wstring> seenDestinations;
        for (auto const& pending : files) {
            if (ToLower(pending.relativePath).rfind(L"data\\", 0) == 0)
                ++dataFiles;
            if (!seenDestinations.insert(ToLower(pending.relativePath)).second)
                Fail(L"A pasta contém dois arquivos que cairiam no mesmo "
                     L"destino: " + pending.relativePath +
                     L". Renomeie um deles e tente de novo.");
        }
        if (dataFiles == 0)
            Fail(L"A pasta DATA está vazia; a cópia do jogo está incompleta.");

        std::sort(files.begin(), files.end(),
                  [](PendingCopy const& a, PendingCopy const& b) {
                      return ToLower(a.relativePath) < ToLower(b.relativePath);
                  });

        Report(progress, L"Pasta válida: " + FormatCount(files.size()) +
                             L" arquivos para copiar.");

        StorageFolder staging = co_await PrepareStagingAsync(local);
        stagingCreated = true;

        for (auto const& folderPath : folders)
            co_await EnsureFolderAsync(staging, folderPath);

        std::size_t done = 0;
        for (auto const& pending : files) {
            ++done;
            Report(progress, L"Copiando arquivo " + FormatCount(done) +
                                 L" de " + FormatCount(files.size()) + L": " +
                                 pending.relativePath);
            StorageFolder destination = staging;
            const std::wstring parent = ParentPath(pending.relativePath);
            if (!parent.empty())
                destination = co_await EnsureFolderAsync(staging, parent);
            co_await pending.file.CopyAsync(
                destination, LeafName(pending.relativePath),
                NameCollisionOption::ReplaceExisting);
        }

        co_await ValidateStagingAsync(staging);
        Report(progress, L"Cópia concluída e validada; substituindo o jogo "
                         L"importado...");
        commitAttempted = true;
        co_await CommitStagingAsync(local, staging);
        committed = true;
        Report(progress, L"Jogo importado com sucesso da pasta (" +
                             FormatCount(files.size()) + L" arquivos).");
    } catch (...) {
        error = DescribeError(std::current_exception());
    }

    if (!committed && stagingCreated && !commitAttempted)
        co_await DiscardStagingAsync(local, progress);
    if (!error.empty()) {
        Report(progress,
               L"Falha na importação da pasta: " + error +
                   (commitAttempted
                        ? L" A cópia nova ficou preservada na pasta "
                          L"game-importing dos dados do app até a próxima "
                          L"tentativa de importação."
                        : L" O jogo anteriormente importado (se havia) "
                          L"não foi alterado."));
        co_return false;
    }
    co_return committed;
}

namespace {

// --- importação por ISO (XDVDFS) -------------------------------------
//
// Layout do XDVDFS (sistema de arquivos do Xbox clássico):
//   - setores de 2048 bytes;
//   - descritor de volume no setor 32 da partição do jogo, ou seja,
//     no offset 0x10000 a partir do início da partição:
//       +0   char[20]  "MICROSOFT*XBOX*MEDIA"
//       +20  uint32    setor da tabela do diretório raiz
//       +24  uint32    tamanho (bytes) da tabela raiz
//       +28  uint64    data/hora do volume (FILETIME; não usamos)
//     (a mesma assinatura se repete no fim do setor do descritor);
//   - cada diretório é uma tabela binária de busca de entradas:
//       +0   uint16    offset (em unidades de 4 bytes) do filho esquerdo
//       +2   uint16    offset (em unidades de 4 bytes) do filho direito
//       +4   uint32    setor inicial do conteúdo
//       +8   uint32    tamanho (bytes) do conteúdo
//       +12  uint8     atributos (0x10 = diretório)
//       +13  uint8     tamanho do nome
//       +14  char[]    nome (ASCII), sem terminador
//     Entradas são alinhadas a 4 bytes, o preenchimento é 0xFF e uma
//     entrada nunca atravessa a fronteira de um setor de 2048 bytes
//     (o resto do setor é preenchido com 0xFF). Filho 0 = sem filho.
//
// Numa XISO (só a partição do jogo) a partição começa no offset 0.
// Num dump completo do disco ela começa depois da partição de vídeo;
// por isso também sondamos os inícios de partição conhecidos de dumps
// completos, sempre conferindo a assinatura antes de aceitar. ISO sem
// assinatura em nenhum deles não é XDVDFS e é rejeitada.

constexpr std::uint32_t kSectorSize = 2048;
constexpr std::uint64_t kVolumeDescriptorOffset = 0x10000; // setor 32
constexpr char kVolumeMagic[] = "MICROSOFT*XBOX*MEDIA";    // 20 bytes
constexpr std::uint8_t kAttributeDirectory = 0x10;
constexpr std::uint32_t kMaxDirectoryTableBytes = 64u * 1024u * 1024u;

struct IsoVolume {
    std::uint64_t partitionOffset = 0;
    std::uint32_t rootSector = 0;
    std::uint32_t rootSize = 0;
};

struct IsoEntry {
    std::wstring name;
    std::wstring relativePath; // destino dentro de LocalFolder\game
    std::uint32_t sector = 0;
    std::uint32_t size = 0;
    bool isDirectory = false;
};

std::uint16_t ReadLe16(std::vector<std::uint8_t> const& data, std::size_t at)
{
    return static_cast<std::uint16_t>(data[at] |
                                      (data[at + 1] << 8));
}

std::uint32_t ReadLe32(std::vector<std::uint8_t> const& data, std::size_t at)
{
    return static_cast<std::uint32_t>(data[at]) |
           (static_cast<std::uint32_t>(data[at + 1]) << 8) |
           (static_cast<std::uint32_t>(data[at + 2]) << 16) |
           (static_cast<std::uint32_t>(data[at + 3]) << 24);
}

std::uint64_t ExtentOffset(IsoVolume const& volume, std::uint32_t sector)
{
    return volume.partitionOffset +
           static_cast<std::uint64_t>(sector) * kSectorSize;
}

void CheckExtent(IsoVolume const& volume, std::uint64_t fileSize,
                 std::uint32_t sector, std::uint32_t size,
                 std::wstring const& what)
{
    if (ExtentOffset(volume, sector) + size > fileSize)
        Fail(L"A ISO está truncada ou corrompida: " + what +
             L" aponta para além do fim do arquivo.");
}

// Lê exatamente count bytes a partir de offset (tabelas e cabeçalhos;
// o conteúdo dos arquivos é copiado em blocos, sem passar por aqui).
// (Parâmetro de saída em vez de IAsyncOperation<std::vector<...>>:
// o TResult de IAsyncOperation precisa ser um tipo WinRT.)
IAsyncAction ReadAtAsync(IRandomAccessStream stream, std::uint64_t offset,
                         std::uint32_t count,
                         std::vector<std::uint8_t>& data)
{
    data.clear();
    if (count == 0)
        co_return;
    stream.Seek(offset);
    DataReader reader(stream);
    const std::uint32_t loaded = co_await reader.LoadAsync(count);
    if (loaded < count)
        Fail(L"A ISO está truncada: não foi possível ler " +
             std::to_wstring(count) + L" bytes no offset " +
             std::to_wstring(offset) + L".");
    data.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i)
        data.push_back(reader.ReadByte());
    reader.DetachStream();
}

// Localiza o descritor de volume XDVDFS. Retorna nullopt se a imagem
// não tiver a assinatura em nenhum início de partição conhecido.
IAsyncOperation<bool> ProbeVolumeAsync(IRandomAccessStream stream,
                                       std::uint64_t fileSize,
                                       IsoVolume& volume)
{
    // 0 = XISO; os demais = partição do jogo em dump completo do disco.
    constexpr std::uint64_t kPartitionOffsets[] = {
        0x00000000ull, 0x18300000ull, 0x0FD90000ull, 0x02080000ull,
    };
    for (std::uint64_t partition : kPartitionOffsets) {
        const std::uint64_t descriptor = partition + kVolumeDescriptorOffset;
        if (descriptor + 36 > fileSize)
            continue;
        std::vector<std::uint8_t> header;
        co_await ReadAtAsync(stream, descriptor, 36, header);
        if (std::memcmp(header.data(), kVolumeMagic, 20) != 0)
            continue;
        volume.partitionOffset = partition;
        volume.rootSector = ReadLe32(header, 20);
        volume.rootSize = ReadLe32(header, 24);
        if (volume.rootSize == 0 ||
            volume.rootSize > kMaxDirectoryTableBytes)
            Fail(L"A ISO tem assinatura XDVDFS, mas o diretório raiz está "
                 L"corrompido (tamanho inválido).");
        CheckExtent(volume, fileSize, volume.rootSector, volume.rootSize,
                    L"o diretório raiz");
        co_return true;
    }
    co_return false;
}

bool IsValidIsoName(std::wstring const& name)
{
    if (name.empty() || name == L"." || name == L"..")
        return false;
    for (wchar_t c : name) {
        if (c < 0x20 || c == L'<' || c == L'>' || c == L':' || c == L'"' ||
            c == L'/' || c == L'\\' || c == L'|' || c == L'?' || c == L'*')
            return false;
    }
    return true;
}

// Interpreta uma tabela de diretório (árvore binária de entradas) e
// devolve as entradas dela, com caminho relativo a relativeBase.
// Tabela só de 0xFF = diretório vazio.
void ParseDirectoryTable(std::vector<std::uint8_t> const& table,
                         std::wstring const& relativeBase,
                         std::vector<IsoEntry>& entries)
{
    if (table.empty())
        return;
    std::vector<std::uint32_t> stack{ 0 };
    std::unordered_set<std::uint32_t> visited;
    std::set<std::wstring> seenNames;
    while (!stack.empty()) {
        const std::uint32_t offset = stack.back();
        stack.pop_back();
        if (!visited.insert(offset).second)
            Fail(L"A ISO está corrompida: ciclo na tabela de diretório de " +
                 (relativeBase.empty() ? std::wstring(L"raiz") : relativeBase) +
                 L".");
        if (offset + 14 > table.size())
            Fail(L"A ISO está corrompida: entrada de diretório fora da "
                 L"tabela de " +
                 (relativeBase.empty() ? std::wstring(L"raiz") : relativeBase) +
                 L".");
        // Preenchimento 0xFF (inclusive tabela de diretório vazio).
        if (table[offset] == 0xFF && table[offset + 1] == 0xFF &&
            table[offset + 2] == 0xFF && table[offset + 3] == 0xFF)
            continue;

        const std::uint16_t left = ReadLe16(table, offset);
        const std::uint16_t right = ReadLe16(table, offset + 2);
        IsoEntry entry;
        entry.sector = ReadLe32(table, offset + 4);
        entry.size = ReadLe32(table, offset + 8);
        entry.isDirectory =
            (table[offset + 12] & kAttributeDirectory) != 0;
        const std::uint8_t nameLength = table[offset + 13];
        if (nameLength == 0 || offset + 14 + nameLength > table.size() ||
            (offset % kSectorSize) + 14 + nameLength > kSectorSize)
            Fail(L"A ISO está corrompida: nome de entrada inválido na "
                 L"tabela de " +
                 (relativeBase.empty() ? std::wstring(L"raiz") : relativeBase) +
                 L".");
        entry.name.reserve(nameLength);
        for (std::uint8_t i = 0; i < nameLength; ++i)
            entry.name.push_back(
                static_cast<wchar_t>(table[offset + 14 + i]));
        if (!IsValidIsoName(entry.name))
            Fail(L"A ISO contém um nome de arquivo inválido: " + entry.name);
        if (!seenNames.insert(ToLower(entry.name)).second)
            Fail(L"A ISO contém dois itens com o mesmo nome em " +
                 (relativeBase.empty() ? std::wstring(L"raiz") : relativeBase) +
                 L": " + entry.name);
        entry.relativePath = relativeBase.empty()
                                 ? entry.name
                                 : relativeBase + L"\\" + entry.name;
        entries.push_back(entry);

        // Filhos: offset gravado em unidades de 4 bytes; 0 = nenhum.
        for (std::uint16_t child : { left, right }) {
            if (child == 0)
                continue;
            const std::uint32_t childOffset =
                static_cast<std::uint32_t>(child) * 4u;
            if (childOffset >= table.size())
                Fail(L"A ISO está corrompida: ponteiro de diretório fora "
                     L"da tabela de " +
                     (relativeBase.empty() ? std::wstring(L"raiz")
                                           : relativeBase) +
                     L".");
            stack.push_back(childOffset);
        }
    }
}

struct IsoSelection {
    std::vector<IsoEntry> files;       // default.xbe + arquivos de DATA
    std::vector<std::wstring> folders; // DATA e subpastas (relativos)
};

// Lê a raiz, confere default.xbe (XBEH) + DATA e coleta recursivamente
// tudo o que será extraído, validando os limites de cada arquivo.
IAsyncAction CollectIsoSelectionAsync(IRandomAccessStream stream,
                                      IsoVolume volume,
                                      std::uint64_t fileSize,
                                      IsoSelection& selection)
{
    std::vector<std::uint8_t> rootTable;
    co_await ReadAtAsync(stream, ExtentOffset(volume, volume.rootSector),
                         volume.rootSize, rootTable);
    std::vector<IsoEntry> rootEntries;
    ParseDirectoryTable(rootTable, L"", rootEntries);

    std::optional<IsoEntry> xbe;
    std::optional<IsoEntry> data;
    for (auto const& entry : rootEntries) {
        if (!entry.isDirectory &&
            EqualsIgnoreCase(entry.name, L"default.xbe"))
            xbe = entry;
        if (entry.isDirectory && EqualsIgnoreCase(entry.name, L"DATA"))
            data = entry;
    }
    if (!xbe)
        Fail(L"A ISO é XDVDFS, mas não contém default.xbe na raiz; não "
             L"parece ser a imagem de um jogo do Xbox clássico.");
    if (!data)
        Fail(L"A ISO é XDVDFS, mas não contém a pasta DATA na raiz; não "
             L"parece ser a imagem deste jogo.");
    CheckExtent(volume, fileSize, xbe->sector, xbe->size, L"o default.xbe");
    if (xbe->size < 4)
        Fail(L"O default.xbe dentro da ISO é pequeno demais para ser o "
             L"executável do jogo.");
    std::vector<std::uint8_t> signature;
    co_await ReadAtAsync(stream, ExtentOffset(volume, xbe->sector), 4,
                         signature);
    if (std::memcmp(signature.data(), "XBEH", 4) != 0)
        Fail(L"O default.xbe dentro da ISO não tem a assinatura XBEH de "
             L"um executável do Xbox clássico.");

    IsoEntry xbeFile = *xbe;
    xbeFile.relativePath = L"default.xbe";
    selection.files.push_back(xbeFile);
    selection.folders.push_back(L"DATA");

    struct PendingDir {
        IsoEntry entry;
        std::wstring relativeBase;
        int depth;
    };
    std::vector<PendingDir> stack{ PendingDir{ *data, L"DATA", 0 } };
    std::set<std::uint64_t> visitedDirs;
    while (!stack.empty()) {
        PendingDir current = stack.back();
        stack.pop_back();
        if (current.depth > 32)
            Fail(L"A pasta DATA da ISO tem subpastas demais (mais de 32 "
                 L"níveis); a imagem pode estar corrompida.");
        const std::uint64_t dirKey =
            (static_cast<std::uint64_t>(current.entry.sector) << 32) |
            current.entry.size;
        if (!visitedDirs.insert(dirKey).second)
            Fail(L"A ISO está corrompida: a pasta " + current.relativeBase +
                 L" aponta para uma tabela de diretório já visitada.");
        if (current.entry.size > kMaxDirectoryTableBytes)
            Fail(L"A ISO está corrompida: tabela de diretório grande "
                 L"demais em " + current.relativeBase + L".");
        CheckExtent(volume, fileSize, current.entry.sector,
                    current.entry.size,
                    L"a pasta " + current.relativeBase);
        std::vector<std::uint8_t> table;
        co_await ReadAtAsync(stream,
                             ExtentOffset(volume, current.entry.sector),
                             current.entry.size, table);
        std::vector<IsoEntry> entries;
        ParseDirectoryTable(table, current.relativeBase, entries);
        for (auto const& entry : entries) {
            if (entry.isDirectory) {
                selection.folders.push_back(entry.relativePath);
                stack.push_back(PendingDir{ entry, entry.relativePath,
                                            current.depth + 1 });
            } else {
                CheckExtent(volume, fileSize, entry.sector, entry.size,
                            L"o arquivo " + entry.relativePath);
                selection.files.push_back(entry);
            }
        }
        if (selection.files.size() > 200000)
            Fail(L"A ISO declara arquivos demais em DATA (mais de 200 "
                 L"mil); a imagem pode estar corrompida.");
    }

    if (selection.files.size() < 2)
        Fail(L"A pasta DATA dentro da ISO está vazia; a imagem do jogo "
             L"está incompleta.");

    std::set<std::wstring> seenDestinations;
    for (auto const& file : selection.files) {
        if (!seenDestinations.insert(ToLower(file.relativePath)).second)
            Fail(L"A ISO contém dois arquivos que cairiam no mesmo "
                 L"destino: " + file.relativePath + L".");
    }
    std::sort(selection.files.begin(), selection.files.end(),
              [](IsoEntry const& a, IsoEntry const& b) {
                  return ToLower(a.relativePath) < ToLower(b.relativePath);
              });
}

// Extrai um arquivo da ISO em blocos de 1 MiB (arquivo grande não vai
// inteiro para a memória), com progresso percentual nos grandes.
IAsyncAction ExtractIsoFileAsync(IRandomAccessStream input,
                                 IsoVolume volume, IsoEntry entry,
                                 StorageFolder destination,
                                 ProgressCallback progress,
                                 std::size_t index, std::size_t total)
{
    StorageFile output = co_await destination.CreateFileAsync(
        LeafName(entry.relativePath),
        CreationCollisionOption::ReplaceExisting);
    auto outputStream = co_await output.OpenAsync(FileAccessMode::ReadWrite);
    input.Seek(ExtentOffset(volume, entry.sector));

    std::uint64_t remaining = entry.size;
    std::uint64_t written = 0;
    int lastPercent = -1;
    constexpr std::uint32_t kChunkBytes = 1024u * 1024u;
    while (remaining > 0) {
        const std::uint32_t toRead = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(remaining, kChunkBytes));
        Buffer buffer(toRead);
        auto chunk = co_await input.ReadAsync(buffer, toRead,
                                              InputStreamOptions::None);
        if (chunk.Length() == 0)
            Fail(L"A ISO está truncada: o arquivo " + entry.relativePath +
                 L" terminou antes do tamanho declarado.");
        co_await outputStream.WriteAsync(chunk);
        remaining -= chunk.Length();
        written += chunk.Length();
        if (entry.size > 16u * 1024u * 1024u) {
            const int percent =
                static_cast<int>(written * 100 / entry.size);
            if (percent >= lastPercent + 10 && percent < 100) {
                lastPercent = percent;
                Report(progress,
                       L"Extraindo arquivo " + FormatCount(index) + L" de " +
                           FormatCount(total) + L": " + entry.relativePath +
                           L" (" + std::to_wstring(percent) + L"%)");
            }
        }
    }
    co_await outputStream.FlushAsync();
    outputStream.Close();
}

} // namespace

IAsyncOperation<bool> ImportIso(ProgressCallback progress)
{
    ImportGuard guard;
    if (!guard.acquired) {
        Report(progress, L"Já existe uma importação em andamento; "
                         L"aguarde ela terminar.");
        co_return false;
    }

    // FileOpenPicker é UI do sistema (no Xbox, a tela do console para
    // escolher o arquivo, ex.: num pendrive USB).
    StorageFile isoFile{ nullptr };
    std::wstring pickerError;
    try {
        FileOpenPicker picker;
        picker.ViewMode(PickerViewMode::List);
        picker.SuggestedStartLocation(PickerLocationId::ComputerFolder);
        picker.FileTypeFilter().Append(L".iso");
        isoFile = co_await picker.PickSingleFileAsync();
    } catch (...) {
        pickerError = DescribeError(std::current_exception());
    }
    if (!pickerError.empty()) {
        Report(progress, L"Não foi possível abrir o seletor de arquivo: " +
                             pickerError);
        co_return false;
    }
    if (!isoFile) {
        Report(progress, L"Importação cancelada: nenhum arquivo foi escolhido.");
        co_return false;
    }

    StorageFolder local{ nullptr };
    bool stagingCreated = false;
    bool commitAttempted = false;
    bool committed = false;
    std::wstring error;
    try {
        local = LocalFolder();
        Report(progress, L"Lendo a ISO escolhida: " +
                             std::wstring(isoFile.Name().c_str()));
        auto parseStream = co_await isoFile.OpenReadAsync();
        const std::uint64_t fileSize = parseStream.Size();

        IsoVolume volume;
        const bool foundVolume =
            co_await ProbeVolumeAsync(parseStream, fileSize, volume);
        if (!foundVolume)
            Fail(L"Este arquivo não é uma ISO do Xbox clássico: não "
                 L"encontrei o sistema de arquivos XDVDFS (assinatura "
                 L"MICROSOFT*XBOX*MEDIA). ISO comum (ISO9660), imagem de "
                 L"outro console ou arquivo comprimido (.zip, .7z, .cci) "
                 L"não serve; escolha a .iso do jogo do Xbox clássico.");
        if (volume.partitionOffset != 0)
            Report(progress,
                   L"ISO de disco completo detectada; usando a partição "
                   L"do jogo no offset " +
                       std::to_wstring(volume.partitionOffset) + L".");

        IsoSelection selection;
        co_await CollectIsoSelectionAsync(parseStream, volume, fileSize,
                                          selection);
        std::uint64_t totalBytes = 0;
        for (auto const& file : selection.files)
            totalBytes += file.size;
        Report(progress,
               L"ISO válida: " + FormatCount(selection.files.size()) +
                   L" arquivos para extrair (default.xbe + DATA, " +
                   std::to_wstring(totalBytes / (1024 * 1024)) + L" MiB).");

        StorageFolder staging = co_await PrepareStagingAsync(local);
        stagingCreated = true;
        for (auto const& folderPath : selection.folders)
            co_await EnsureFolderAsync(staging, folderPath);

        // Fluxo separado para a extração, para não misturar com o
        // DataReader usado na leitura das tabelas.
        auto extractStream = co_await isoFile.OpenReadAsync();
        std::size_t done = 0;
        for (auto const& file : selection.files) {
            ++done;
            Report(progress, L"Extraindo arquivo " + FormatCount(done) +
                                 L" de " +
                                 FormatCount(selection.files.size()) +
                                 L": " + file.relativePath);
            StorageFolder destination = staging;
            const std::wstring parent = ParentPath(file.relativePath);
            if (!parent.empty())
                destination = co_await EnsureFolderAsync(staging, parent);
            co_await ExtractIsoFileAsync(extractStream, volume, file,
                                         destination, progress, done,
                                         selection.files.size());
        }

        co_await ValidateStagingAsync(staging);
        Report(progress, L"Extração concluída e validada; substituindo o "
                         L"jogo importado...");
        commitAttempted = true;
        co_await CommitStagingAsync(local, staging);
        committed = true;
        Report(progress, L"Jogo importado com sucesso da ISO (" +
                             FormatCount(selection.files.size()) +
                             L" arquivos).");
    } catch (...) {
        error = DescribeError(std::current_exception());
    }

    if (!committed && stagingCreated && !commitAttempted)
        co_await DiscardStagingAsync(local, progress);
    if (!error.empty()) {
        Report(progress,
               L"Falha na importação da ISO: " + error +
                   (commitAttempted
                        ? L" A cópia extraída ficou preservada na pasta "
                          L"game-importing dos dados do app até a próxima "
                          L"tentativa de importação."
                        : L" O jogo anteriormente importado (se havia) "
                          L"não foi alterado."));
        co_return false;
    }
    co_return committed;
}

bool GameDataReady()
{
    const std::filesystem::path gameDir(GameDir());
    std::error_code ec;
    if (!std::filesystem::is_regular_file(gameDir / L"default.xbe", ec))
        return false;
    if (!std::filesystem::is_directory(gameDir / L"DATA", ec))
        return false;
    std::ifstream xbe(gameDir / L"default.xbe", std::ios::binary);
    char signature[4]{};
    if (!xbe.read(signature, sizeof(signature)))
        return false;
    return std::memcmp(signature, "XBEH", 4) == 0;
}

std::wstring GameDataProblem()
{
    const std::filesystem::path gameDir(GameDir());
    std::error_code ec;
    if (!std::filesystem::is_directory(gameDir, ec))
        return L"O jogo ainda não foi importado. Em Armazenamento, "
               L"selecione a pasta do jogo (default.xbe + DATA) ou o "
               L"arquivo ISO da sua cópia.";
    const auto xbePath = gameDir / L"default.xbe";
    if (!std::filesystem::is_regular_file(xbePath, ec))
        return L"Falta o arquivo default.xbe nos dados importados. "
               L"Importe o jogo de novo (pasta ou ISO).";
    const auto xbeSize = std::filesystem::file_size(xbePath, ec);
    if (ec || xbeSize < 4096)
        return L"O default.xbe importado está incompleto (pequeno "
               L"demais). Importe o jogo de novo (pasta ou ISO).";
    std::ifstream xbe(xbePath, std::ios::binary);
    char signature[4]{};
    if (!xbe.read(signature, sizeof(signature)) ||
        std::memcmp(signature, "XBEH", 4) != 0)
        return L"O default.xbe importado não é de um jogo do Xbox "
               L"clássico (sem assinatura XBEH). Importe a cópia certa.";
    const auto dataDir = gameDir / L"DATA";
    if (!std::filesystem::is_directory(dataDir, ec))
        return L"Falta a pasta DATA nos dados importados. Importe o "
               L"jogo de novo (pasta com default.xbe + DATA, ou ISO).";
    if (std::filesystem::is_empty(dataDir, ec) || ec)
        return L"A pasta DATA importada está vazia; a cópia está "
               L"incompleta. Importe o jogo de novo.";
    return L"";
}

std::wstring GameDir()
{
    return LocalFolderPath() + L"\\" + kGameFolderName;
}

namespace {
std::wstring ExternalPathFile() { return LocalFolderPath() + L"\\pasta-externa.txt"; }
} // namespace

std::wstring ExternalDir()
{
    std::wifstream in(ExternalPathFile());
    std::wstring path;
    std::getline(in, path);
    if (path.empty()) return L"";
    std::error_code ec;
    return std::filesystem::is_directory(path, ec) ? path : L"";
}

void ClearExternalFolder()
{
    std::error_code ec;
    std::filesystem::remove(ExternalPathFile(), ec);
    try {
        auto fal = AccessCache::StorageApplicationPermissions::FutureAccessList();
        if (fal.ContainsItem(L"ea1943-externa")) fal.Remove(L"ea1943-externa");
    } catch (...) {}
}

IAsyncOperation<bool> ChooseExternalFolder(ProgressCallback progress)
{
    StorageFolder folder{ nullptr };
    try {
        FolderPicker picker;
        picker.SuggestedStartLocation(PickerLocationId::ComputerFolder);
        picker.FileTypeFilter().Append(L"*");
        folder = co_await picker.PickSingleFolderAsync();
    } catch (...) {
        Report(progress, L"Não foi possível abrir o seletor: " +
                             DescribeError(std::current_exception()));
        co_return false;
    }
    if (!folder) {
        Report(progress, L"Seleção cancelada: nenhuma pasta escolhida.");
        co_return false;
    }
    try {
        // Token persistente: o acesso sobrevive a fechar o app e a
        // instalar versão nova por cima (mesma identidade do pacote).
        AccessCache::StorageApplicationPermissions::FutureAccessList()
            .AddOrReplace(L"ea1943-externa", folder);
        const std::wstring path(folder.Path().c_str());
        for (const wchar_t* sub : { L"saves", L"texturas", L"config" }) {
            std::error_code ec;
            std::filesystem::create_directories(
                std::filesystem::path(path) / sub, ec);
        }
        std::wofstream out(ExternalPathFile(), std::ios::trunc);
        out << path;
        Report(progress, L"Pasta externa definida: " + path +
            L" (saves, texturas e config vão para lá).");
        co_return true;
    } catch (...) {
        Report(progress, L"Não foi possível usar essa pasta: " +
                             DescribeError(std::current_exception()));
        co_return false;
    }
}

std::wstring TexturesDir()
{
    const std::wstring ext = ExternalDir();
    std::wstring path = ext.empty()
        ? LocalFolderPath() + L"\\texturas"
        : ext + L"\\texturas";
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path), ec);
    return path;
}

std::wstring SaveDir()
{
    const std::wstring ext = ExternalDir();
    std::wstring path = ext.empty()
        ? LocalFolderPath() + L"\\" + kSavesFolderName
        : ext + L"\\" + kSavesFolderName;
    // Lança filesystem_error se não conseguir criar (documentado no .h).
    std::filesystem::create_directories(std::filesystem::path(path));
    return path;
}

} // namespace ea1943::game_import
