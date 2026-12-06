#include "errno.h"
#include "string.h"

int errno = 0;

char *strerror(int errnum) {
    switch (errnum) {
        case 0:         return "Success";
        case EPERM:     return "Operation not permitted";
        case ENOENT:    return "No such file or directory";
        case ESRCH:     return "No such process";
        case EINTR:     return "Interrupted system call";
        case EIO:       return "Input/output error";
        case ENOEXEC:   return "Exec format error";
        case EBADF:     return "Bad file descriptor";
        case ECHILD:    return "No child processes";
        case EAGAIN:    return "Resource temporarily unavailable";
        case ENOMEM:    return "Cannot allocate memory";
        case EACCES:    return "Permission denied";
        case EFAULT:    return "Bad address";
        case EBUSY:     return "Device or resource busy";
        case EEXIST:    return "File exists";
        case ENOTDIR:   return "Not a directory";
        case EISDIR:    return "Is a directory";
        case EINVAL:    return "Invalid argument";
        case ENOTTY:    return "Inappropriate ioctl for device";
        case ESPIPE:    return "Illegal seek";
        case EPIPE:     return "Broken pipe";
        case ERANGE:    return "Numerical result out of range";
        case ENOSYS:    return "Function not implemented";
        case ENOTEMPTY: return "Directory not empty";
        default:        return "Unknown error";
    }
}
