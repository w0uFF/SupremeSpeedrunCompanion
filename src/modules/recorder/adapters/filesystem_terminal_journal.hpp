#pragma once
#include "src/modules/recorder/public/terminal_journal.hpp"
#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <system_error>
#include <vector>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace supreme::recorder::handoff::terminal_journal {
// A private, serialized, quiescent owner is mandatory. Not a sandbox against
// concurrent hostile same-user mutation. Platform adapters share the policy port.
#ifndef _WIN32
class FilesystemStore final : public Store {
    struct Handle {
        int fd;
        explicit Handle(int f):fd(f){if(fd<0)throw std::runtime_error("terminal open");}
        ~Handle(){if(fd>=0)(void)::close(fd);}
        Handle(const Handle&)=delete;
        Handle& operator=(const Handle&)=delete;
        void close_checked(){const int f=std::exchange(fd,-1);if(::close(f))throw std::runtime_error("terminal close");}
    };
    struct Read { File file; dev_t device; ino_t inode; };
    const Validator& validator_;
    Handle root_;
    static constexpr std::size_t limit=128u*1024u;
    static void require(bool b,const char* message){if(!b)throw std::runtime_error(message);}
    static int open_root(const std::filesystem::path& p){
        require(p.is_absolute() && p!=p.root_path() && !p.filename().empty() && p.native().find('\0')==std::string::npos,"explicit root required");
        Handle current(::open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));
        for(const auto& component:p.relative_path()){
            require(component!="." && component!=".." && !component.empty(),"invalid root component");
            Handle next(::openat(current.fd,component.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
            current.close_checked();current.fd=std::exchange(next.fd,-1);
        }
        struct stat st{};require(::fstat(current.fd,&st)==0 && S_ISDIR(st.st_mode) && st.st_uid==::geteuid() && !(st.st_mode&0077),"private root required");
        return std::exchange(current.fd,-1);
    }
    static std::string name(std::string_view token,bool partial){
        require(valid_token(token),"invalid terminal token");return std::string(token)+".terminal-v1"+(partial?".partial":"");
    }
    static struct stat metadata(int fd){struct stat st{};require(::fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_uid==::geteuid() && !(st.st_mode&0077),"invalid terminal file");return st;}
    static bool same(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev && a.st_ino==b.st_ino;}
    std::optional<Read> read(std::string_view token,bool partial) const {
        const auto n=name(token,partial);struct stat path{};
        if(::fstatat(root_.fd,n.c_str(),&path,AT_SYMLINK_NOFOLLOW)){if(errno==ENOENT)return {};throw std::runtime_error("terminal status");}
        require(S_ISREG(path.st_mode),"nonregular terminal file");
        Handle h(::openat(root_.fd,n.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
        const auto st=metadata(h.fd);require(same(st,path),"terminal identity changed");
        std::string bytes;bool bounded=st.st_size>0 && static_cast<std::uintmax_t>(st.st_size)<=limit;
        if(bounded){char buf[4096];while(bytes.size()<=limit){const auto remaining=limit+1-bytes.size();const auto amount=::read(h.fd,buf,std::min(sizeof(buf),remaining));if(amount<0 && errno==EINTR)continue;require(amount>=0,"terminal read");if(!amount)break;bytes.append(buf,static_cast<std::size_t>(amount));}bounded=bytes.size()<=limit && bytes.size()==static_cast<std::uintmax_t>(st.st_size);}
        struct stat after{};require(::fstatat(root_.fd,n.c_str(),&after,AT_SYMLINK_NOFOLLOW)==0 && same(st,after) && st.st_nlink==after.st_nlink && st.st_size==after.st_size,"terminal changed during read");
        h.close_checked();
        const bool valid=bounded && validator_.canonical_for_token(token,bytes);
        return Read{File{std::move(bytes),static_cast<std::uint64_t>(st.st_nlink),valid},st.st_dev,st.st_ino};
    }
    void sync_root(){require(::fsync(root_.fd)==0,"terminal directory flush");}
public:
    FilesystemStore(const std::filesystem::path& root,const Validator& validator):validator_(validator),root_(open_root(root)){}
    Observation inspect(std::string_view token) override {
        auto p=read(token,true),f=read(token,false);Observation o;
        if(p && f)o.same_file=p->device==f->device && p->inode==f->inode;
        if(p)o.partial=std::move(p->file);
        if(f)o.final=std::move(f->file);
        return o;
    }
    void create_partial(std::string_view token,std::string_view bytes) override {
        require(!bytes.empty() && bytes.size()<=limit && validator_.canonical_for_token(token,bytes),"invalid desired record");
        require(classify(inspect(token))==State::missing,"terminal already exists");
        Handle h(::openat(root_.fd,name(token,true).c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
        while(!bytes.empty()){const auto n=::write(h.fd,bytes.data(),bytes.size());if(n<0 && errno==EINTR)continue;require(n>0,"terminal write");bytes.remove_prefix(static_cast<std::size_t>(n));}
        require(::fsync(h.fd)==0,"terminal file flush");h.close_checked();sync_root();
    }
    void flush_partial(std::string_view token) override {
        require(classify(inspect(token))==State::pending,"terminal not pending");
        const auto n=name(token,true);Handle h(::openat(root_.fd,n.c_str(),O_RDWR|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));
        const auto st=metadata(h.fd);struct stat path{};require(st.st_nlink==1 && ::fstatat(root_.fd,n.c_str(),&path,AT_SYMLINK_NOFOLLOW)==0 && same(st,path),"terminal flush identity");
        require(::fsync(h.fd)==0,"terminal flush");h.close_checked();sync_root();
    }
    void publish_no_replace(std::string_view token) override {
        require(classify(inspect(token))==State::pending,"terminal not pending");
        require(::linkat(root_.fd,name(token,true).c_str(),root_.fd,name(token,false).c_str(),0)==0,"terminal no-replace publish");sync_root();
    }
    void confirm_committed(std::string_view token,std::string_view bytes) override {
        const auto before=read(token,false);
        require(!read(token,true) && before && before->file.links==1 && before->file.canonical_for_token && before->file.bytes==bytes,"terminal committed mismatch");
        const auto n=name(token,false);
        Handle h(::openat(root_.fd,n.c_str(),O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
        const auto st=metadata(h.fd);
        require(st.st_dev==before->device && st.st_ino==before->inode && st.st_nlink==1 && st.st_size>=0 && static_cast<std::uintmax_t>(st.st_size)==bytes.size(),"terminal committed identity");
        require(::fsync(h.fd)==0,"terminal committed flush");
        sync_root();
        const auto after=read(token,false);
        require(!read(token,true) && after && after->device==st.st_dev && after->inode==st.st_ino && after->file.links==1 && after->file.canonical_for_token && after->file.bytes==bytes,"terminal committed readback");
        h.close_checked();
    }
    void remove_verified_alias(std::string_view token,std::string_view bytes) override {
        const auto p=read(token,true),f=read(token,false);
        require(p && f && p->device==f->device && p->inode==f->inode && p->file.links==2 && f->file.links==2 && p->file.canonical_for_token && f->file.canonical_for_token && p->file.bytes==bytes && f->file.bytes==bytes,"terminal alias mismatch");
        // A recovered alias may precede any acknowledged file flush. Confirm
        // the exact underlying file and both names before dropping either name.
        const auto n=name(token,false);
        Handle h(::openat(root_.fd,n.c_str(),O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
        const auto st=metadata(h.fd);
        require(st.st_dev==f->device && st.st_ino==f->inode && st.st_nlink==2 &&
                st.st_size>=0 && static_cast<std::uintmax_t>(st.st_size)==bytes.size(),"terminal alias flush identity");
        require(::fsync(h.fd)==0,"terminal alias file flush");
        const auto exact=[&](const std::optional<Read>& value,std::uint64_t links){
            return value && value->device==st.st_dev && value->inode==st.st_ino &&
                   value->file.links==links && value->file.canonical_for_token && value->file.bytes==bytes;
        };
        require(exact(read(token,true),2) && exact(read(token,false),2),"terminal alias flush readback");
        h.close_checked();
        // Confirm publication before removing the verified redundant name.
        sync_root();require(::unlinkat(root_.fd,name(token,true).c_str(),0)==0,"terminal alias removal");sync_root();
        require(!read(token,true) && exact(read(token,false),1),"terminal final identity mismatch");
    }
};
#else
// Windows staging/inspection candidate: fixed NTFS, verified owner-only ACL,
// and a serialized quiescent owner. No supported non-elevated namespace
// confirmation has been established. Never acknowledge durable publication or
// remove the last redundant name on that basis. No elevation or fallback.
class FilesystemStore final : public Store {
    static void require(bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    }
    [[noreturn]] static void win_error(const char* message, DWORD error) {
        throw std::system_error(static_cast<int>(error), std::system_category(), message);
    }
    static void checked(BOOL ok, const char* message) {
        if (!ok) win_error(message, ::GetLastError());
    }
    struct Handle {
        HANDLE value;
        explicit Handle(HANDLE h) : value(h) {
            if (h == INVALID_HANDLE_VALUE) win_error("terminal open", ::GetLastError());
        }
        ~Handle() { if (value != INVALID_HANDLE_VALUE) (void)::CloseHandle(value); }
        Handle(const Handle&) = delete;
        Handle& operator=(const Handle&) = delete;
        Handle(Handle&& other) noexcept : value(std::exchange(other.value, INVALID_HANDLE_VALUE)) {}
        void close_checked() {
            const auto h = std::exchange(value, INVALID_HANDLE_VALUE);
            checked(::CloseHandle(h), "terminal close");
        }
    };
    // The prototype deliberately accepts only the effective user as owner and
    // as the sole allowed principal. Refuse impersonation, null/complex DACLs,
    // and broader ACLs rather than guessing at effective permissions.
    static std::vector<unsigned char> user_token() {
        HANDLE raw = nullptr;
        if (::OpenThreadToken(::GetCurrentThread(), TOKEN_QUERY, TRUE, &raw)) {
            Handle thread(raw);
            throw std::runtime_error("terminal impersonation unsupported");
        }
        require(::GetLastError() == ERROR_NO_TOKEN, "terminal thread token unavailable");
        checked(::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &raw), "terminal process token");
        Handle token(raw);
        DWORD needed = 0;
        require(!::GetTokenInformation(token.value, TokenUser, nullptr, 0, &needed) &&
                ::GetLastError() == ERROR_INSUFFICIENT_BUFFER && needed >= sizeof(TOKEN_USER) && needed <= 65536,
                "terminal token size");
        std::vector<unsigned char> data(needed);
        checked(::GetTokenInformation(token.value, TokenUser, data.data(), needed, &needed), "terminal token user");
        require(::IsValidSid(reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid) != FALSE, "terminal token SID");
        token.close_checked();
        return data;
    }
    static void verify_private_acl(HANDLE h) {
        auto data = user_token();
        const auto user = reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid;
        PSID owner = nullptr;
        PACL acl = nullptr;
        PSECURITY_DESCRIPTOR sd = nullptr;
        const auto error = ::GetSecurityInfo(h, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                             &owner, nullptr, &acl, nullptr, &sd);
        struct SecurityGuard { PSECURITY_DESCRIPTOR p; ~SecurityGuard(){if(p)(void)::LocalFree(p);} } guard{sd};
        if (error != ERROR_SUCCESS) win_error("terminal ACL query", error);
        require(sd && owner && ::IsValidSid(owner) && ::EqualSid(owner,user) && acl && ::IsValidAcl(acl),
                "terminal private owner/DACL required");
        BOOL present = FALSE, defaulted = FALSE;
        PACL actual = nullptr;
        checked(::GetSecurityDescriptorDacl(sd, &present, &actual, &defaulted), "terminal DACL descriptor");
        require(present && actual == acl && acl->AceCount > 0, "terminal explicit private DACL required");
        bool owner_allow = false;
        for (DWORD i=0; i<acl->AceCount; ++i) {
            void* raw = nullptr;
            checked(::GetAce(acl, i, &raw), "terminal ACE query");
            const auto* header = static_cast<const ACE_HEADER*>(raw);
            require(header->AceType == ACCESS_ALLOWED_ACE_TYPE &&
                    header->AceSize >= sizeof(ACCESS_ALLOWED_ACE), "terminal complex ACL unsupported");
            const auto* ace = static_cast<const ACCESS_ALLOWED_ACE*>(raw);
            auto sid = const_cast<DWORD*>(&ace->SidStart);
            require(::IsValidSid(sid) && ::EqualSid(sid,user), "terminal non-owner ACL refused");
            if (!(header->AceFlags & INHERIT_ONLY_ACE)) owner_allow = true;
        }
        require(owner_allow, "terminal owner access ACE required");
    }
    // Explicit protected owner-only ACL for CREATE_NEW, before any bytes are
    // written. Do not rely on inheritance from an otherwise private root.
    struct PrivateCreation {
        std::vector<unsigned char> data = user_token();
        SECURITY_DESCRIPTOR sd{};
        alignas(ACL) unsigned char acl_bytes[sizeof(ACL)+sizeof(ACCESS_ALLOWED_ACE)+SECURITY_MAX_SID_SIZE]{};
        SECURITY_ATTRIBUTES attributes{};
        PrivateCreation() {
            const auto user = reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid;
            auto* acl = reinterpret_cast<PACL>(acl_bytes);
            checked(::InitializeAcl(acl, static_cast<DWORD>(sizeof acl_bytes), ACL_REVISION), "terminal creation ACL");
            checked(::AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, user), "terminal creation ACE");
            checked(::InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION), "terminal creation descriptor");
            checked(::SetSecurityDescriptorOwner(&sd, user, FALSE), "terminal creation owner");
            checked(::SetSecurityDescriptorDacl(&sd, TRUE, acl, FALSE), "terminal creation DACL");
            checked(::SetSecurityDescriptorControl(&sd, SE_DACL_PROTECTED, SE_DACL_PROTECTED), "terminal creation ACL protection");
            attributes.nLength = static_cast<DWORD>(sizeof attributes);
            attributes.lpSecurityDescriptor = &sd;
            attributes.bInheritHandle = FALSE;
        }
        PrivateCreation(const PrivateCreation&) = delete;
        PrivateCreation& operator=(const PrivateCreation&) = delete;
    };
    [[noreturn]] static void namespace_unconfirmed() {
        throw std::runtime_error("terminal Windows namespace confirmation unavailable; preserve evidence");
    }
    using Info = BY_HANDLE_FILE_INFORMATION;
    struct Read { File file; Info info; };
    const Validator& validator_;
    const std::filesystem::path root_;
    Handle root_handle_;
    const Info root_info_;
    static constexpr std::size_t limit = projection::max_bytes;

    static bool same(const Info& a, const Info& b) noexcept {
        return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
               a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
    }
    static std::uint64_t size(const Info& info) noexcept {
        return (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    }
    static bool same_shape(const Info& a, const Info& b) noexcept {
        return same(a, b) && a.nNumberOfLinks == b.nNumberOfLinks && size(a) == size(b);
    }
    static Info metadata(HANDLE h, bool directory) {
        require(::GetFileType(h) == FILE_TYPE_DISK, "terminal non-disk object");
        Info info{};
        checked(::GetFileInformationByHandle(h, &info), "terminal metadata");
        require(!(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) &&
                ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == directory,
                "terminal reparse or wrong object type");
        if (!directory) require(info.nNumberOfLinks != 0, "terminal missing file link");
        return info;
    }
    static bool safe_component(std::wstring_view part) {
        if (part.empty() || part == L"." || part == L".." || part.back() == L'.' || part.back() == L' ')
            return false;
        for (const auto c : part)
            if (c < L' ' || std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos) return false;
        // Reject DOS devices even when a suffix is supplied; do not open them.
        auto base = std::wstring(part.substr(0, part.find(L'.')));
        while (!base.empty() && base.back() == L' ') base.pop_back();
        for (auto& c : base) if (c >= L'a' && c <= L'z') c = static_cast<wchar_t>(c - L'a' + L'A');
        if (base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL" ||
            base == L"CONIN$" || base == L"CONOUT$") return false;
        if (base.size() == 4 && (base.compare(0, 3, L"COM") == 0 || base.compare(0, 3, L"LPT") == 0) &&
            ((base[3] >= L'1' && base[3] <= L'9') || base[3] == L'\u00b9' ||
             base[3] == L'\u00b2' || base[3] == L'\u00b3')) return false;
        return true;
    }
    static std::filesystem::path normalize(std::filesystem::path p) {
        p.make_preferred();
        const auto drive = p.root_name().native();
        require(p.is_absolute() && p != p.root_path() && !p.filename().empty() &&
                p.native().find(L'\0') == std::wstring::npos && drive.size() == 2 && drive[1] == L':' &&
                ((drive[0] >= L'A' && drive[0] <= L'Z') || (drive[0] >= L'a' && drive[0] <= L'z')),
                "explicit drive-letter terminal root required");
        for (const auto& part : p.relative_path())
            require(safe_component(part.native()), "invalid terminal root component");
        // No extended-path namespace, ADS, or long-path manifest dependency.
        require((p / L"00000000000000000000000000000000.terminal-v1.partial").native().size() <
                static_cast<std::size_t>(MAX_PATH), "terminal path too long");
        return p;
    }
    static Handle open_directory(const std::filesystem::path& p, DWORD serial) {
        Handle h(::CreateFileW(p.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                              nullptr));
        require(metadata(h.value, true).dwVolumeSerialNumber == serial, "terminal directory volume changed");
        return h;
    }
    static Handle open_root(const std::filesystem::path& p) {
        const auto drive = p.root_path();
        require(::GetDriveTypeW(drive.c_str()) == DRIVE_FIXED, "fixed local terminal drive required");
        DWORD serial = 0, flags = 0;
        wchar_t filesystem[32]{};
        checked(::GetVolumeInformationW(drive.c_str(), nullptr, 0, &serial, nullptr, &flags,
                                        filesystem, static_cast<DWORD>(sizeof filesystem / sizeof *filesystem)),
                "terminal volume information");
        require(std::wstring_view(filesystem) == L"NTFS" && (flags & FILE_SUPPORTS_HARD_LINKS) != 0 &&
                (flags & FILE_PERSISTENT_ACLS) != 0, "NTFS hard links and ACL-capable volume required");
        // Open every component as the directory itself, including the drive root.
        // The caller excludes concurrent renames/reparse changes of ancestors.
        auto current = drive;
        auto top = open_directory(current, serial);
        // A substituted drive may hide ancestor components. Require the opened
        // drive root to be the actual volume GUID root, not a mapped subfolder.
        wchar_t volume[MAX_PATH]{}, opened[MAX_PATH]{};
        checked(::GetVolumeNameForVolumeMountPointW(drive.c_str(),volume,MAX_PATH), "terminal volume mount point");
        const auto length=::GetFinalPathNameByHandleW(top.value,opened,MAX_PATH,FILE_NAME_NORMALIZED|VOLUME_NAME_GUID);
        require(length>0 && length<MAX_PATH && ::CompareStringOrdinal(volume,-1,opened,-1,TRUE)==CSTR_EQUAL,
                "terminal drive is not the actual volume root");
        top.close_checked();
        for (const auto& part : p.relative_path()) {
            current /= part;
            auto h = open_directory(current, serial);
            h.close_checked();
        }
        Handle root(::CreateFileW(p.c_str(), FILE_READ_ATTRIBUTES | READ_CONTROL,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        require(metadata(root.value, true).dwVolumeSerialNumber == serial, "terminal root volume changed");
        verify_private_acl(root.value);
        return root;
    }
    void check_root() const {
        auto current = open_root(root_);
        require(same(root_info_, metadata(root_handle_.value, true)) &&
                same(root_info_, metadata(current.value, true)), "terminal root identity changed");
        current.close_checked();
    }
    std::filesystem::path slot(std::string_view token, bool partial) const {
        require(valid_token(token), "invalid terminal token");
        check_root();
        std::wstring filename;
        for (const char c : token) filename.push_back(static_cast<wchar_t>(c));
        filename += L".terminal-v1";
        if (partial) filename += L".partial";
        return root_ / filename;
    }
    Info file_metadata(HANDLE h) const {
        const auto info = metadata(h, false);
        require(info.dwVolumeSerialNumber == root_info_.dwVolumeSerialNumber, "terminal file volume changed");
        verify_private_acl(h);
        return info;
    }
    static bool exact(const Read& read, std::string_view bytes, DWORD links) {
        return read.file.canonical_for_token && read.file.bytes == bytes && read.info.nNumberOfLinks == links;
    }
    static bool same_record(const Read& a, const Read& b) {
        return same_shape(a.info, b.info) && a.file.canonical_for_token == b.file.canonical_for_token &&
               a.file.bytes == b.file.bytes;
    }
    std::optional<Read> read(std::string_view token, bool partial) const {
        const auto path = slot(token, partial);
        const auto raw = ::CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                       FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (raw == INVALID_HANDLE_VALUE) {
            const auto error = ::GetLastError();
            // A missing ancestor, access denial or sharing violation is not absence.
            if (error == ERROR_FILE_NOT_FOUND) { check_root(); return {}; }
            win_error("terminal read open", error);
        }
        Handle h(raw);
        const auto before = file_metadata(h.value);
        std::string bytes;
        bool bounded = size(before) > 0 && size(before) <= limit;
        if (bounded) {
            char buffer[4096];
            while (bytes.size() <= limit) {
                const auto requested = static_cast<DWORD>(std::min(sizeof buffer, limit + 1 - bytes.size()));
                DWORD received = 0;
                checked(::ReadFile(h.value, buffer, requested, &received, nullptr), "terminal read");
                require(received <= requested, "terminal read count");
                if (!received) break;
                bytes.append(buffer, static_cast<std::size_t>(received));
            }
            bounded = bytes.size() <= limit && bytes.size() == size(before);
        }
        require(same_shape(before, file_metadata(h.value)), "terminal changed during read");
        h.close_checked();
        // Reopen the name after closing the exclusive data handle. This detects
        // unexpected identity changes; it is not an adversarial race guarantee.
        const auto again = slot(token, partial);
        Handle named(::CreateFileW(again.c_str(), FILE_READ_ATTRIBUTES | READ_CONTROL, 0, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        require(same_shape(before, file_metadata(named.value)), "terminal readback identity changed");
        named.close_checked();
        const bool canonical = bounded && validator_.canonical_for_token(token, bytes);
        return Read{File{std::move(bytes), static_cast<std::uint64_t>(before.nNumberOfLinks), canonical}, before};
    }
    void flush_checked(std::string_view token, bool partial, const Read& before) const {
        const auto path = slot(token, partial);
        Handle h(::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_WRITE_THROUGH, nullptr));
        require(same_shape(before.info, file_metadata(h.value)), "terminal flush identity changed");
        checked(::FlushFileBuffers(h.value), "terminal file flush");
        require(same_shape(before.info, file_metadata(h.value)), "terminal changed during flush");
        h.close_checked();
        const auto after = read(token, partial);
        require(after && same_record(before, *after), "terminal flush readback mismatch");
    }
    static bool exact_alias(const std::optional<Read>& partial, const std::optional<Read>& final,
                            std::string_view bytes) {
        return partial && final && same_shape(partial->info, final->info) &&
               exact(*partial, bytes, 2) && exact(*final, bytes, 2);
    }
public:
    FilesystemStore(const std::filesystem::path& root, const Validator& validator)
        : validator_(validator), root_(normalize(root)), root_handle_(open_root(root_)),
          root_info_(metadata(root_handle_.value, true)) {}
    Observation inspect(std::string_view token) override {
        auto p = read(token, true), f = read(token, false);
        Observation o;
        if (p && f) o.same_file = same(p->info, f->info);
        if (p) o.partial = std::move(p->file);
        if (f) o.final = std::move(f->file);
        return o;
    }
    void create_partial(std::string_view token, std::string_view bytes) override {
        require(valid_token(token) && !bytes.empty() && bytes.size() <= limit &&
                validator_.canonical_for_token(token, bytes), "invalid desired record");
        require(classify(inspect(token)) == State::missing, "terminal already exists");
        const auto path = slot(token, true);
        PrivateCreation creation;
        Handle h(::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, &creation.attributes, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr));
        const auto created = file_metadata(h.value);
        require(created.nNumberOfLinks == 1 && size(created) == 0, "terminal new file identity");
        auto remaining = bytes;
        while (!remaining.empty()) {
            const auto requested = static_cast<DWORD>(remaining.size());
            DWORD written = 0;
            checked(::WriteFile(h.value, remaining.data(), requested, &written, nullptr), "terminal write");
            require(written > 0 && written <= requested, "terminal write count");
            remaining.remove_prefix(static_cast<std::size_t>(written));
        }
        checked(::FlushFileBuffers(h.value), "terminal new file flush");
        const auto flushed = file_metadata(h.value);
        require(same(created, flushed) && flushed.nNumberOfLinks == 1 && size(flushed) == bytes.size(),
                "terminal new file size or identity");
        h.close_checked();
        const auto after = read(token, true);
        require(after && same_shape(flushed, after->info) && exact(*after, bytes, 1) && !read(token, false),
                "terminal new file readback mismatch");
    }
    void flush_partial(std::string_view token) override {
        const auto before = read(token, true);
        require(before && exact(*before, before->file.bytes, 1) && !read(token, false), "terminal not pending");
        flush_checked(token, true, *before);
        require(!read(token, false), "terminal final appeared during partial flush");
    }
    void publish_no_replace(std::string_view token) override {
        const auto before = read(token, true);
        require(before && exact(*before, before->file.bytes, 1) && !read(token, false), "terminal not pending");
        const auto partial = slot(token, true), final = slot(token, false);
        checked(::CreateHardLinkW(final.c_str(), partial.c_str(), nullptr), "terminal no-replace publish");
        const auto p = read(token, true), f = read(token, false);
        require(exact_alias(p, f, before->file.bytes) && same(before->info, f->info), "terminal publication identity");
        flush_checked(token, false, *f);
        const auto p_after = read(token, true), f_after = read(token, false);
        require(exact_alias(p_after, f_after, before->file.bytes) && same(before->info, f_after->info),
                "terminal publication readback mismatch");
        // Exact visible alias is evidence, not acknowledged namespace persistence.
        namespace_unconfirmed();
    }
    void confirm_committed(std::string_view token, std::string_view bytes) override {
        const auto before = read(token, false);
        require(before && exact(*before, bytes, 1) && !read(token, true), "terminal committed mismatch");
        flush_checked(token, false, *before);
        const auto after = read(token, false);
        require(after && exact(*after, bytes, 1) && same_record(*before, *after) && !read(token, true),
                "terminal committed readback mismatch");
        namespace_unconfirmed();
    }
    void remove_verified_alias(std::string_view token, std::string_view bytes) override {
        const auto p = read(token, true), f = read(token, false);
        require(exact_alias(p, f, bytes), "terminal alias mismatch");
        // Flush file data before dropping the verified redundant name. Windows
        // does not give this operation the POSIX directory-fsync contract.
        flush_checked(token, false, *f);
        const auto p_again = read(token, true), f_again = read(token, false);
        require(exact_alias(p_again, f_again, bytes) && same_record(*p, *p_again) && same_record(*f, *f_again),
                "terminal alias changed before removal");
        // Both names remain. File flush/readback is necessary but insufficient
        // to establish the parent-directory namespace contract on Windows.
        namespace_unconfirmed();
    }
};
#endif
}
