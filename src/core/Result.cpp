#include "Result.h"

#include <QCoreApplication>

namespace flipx {

QString describe(ErrorCode code)
{
    switch (code) {
    case ErrorCode::None: return QCoreApplication::translate("flipx", "No error");
    case ErrorCode::FileNotFound: return QCoreApplication::translate("flipx", "The file could not be found.");
    case ErrorCode::FileUnreadable: return QCoreApplication::translate("flipx", "The file could not be read.");
    case ErrorCode::InvalidFormat: return QCoreApplication::translate("flipx", "The file is not a valid PDF document or is damaged.");
    case ErrorCode::PasswordRequired: return QCoreApplication::translate("flipx", "This document is protected by a password.");
    case ErrorCode::IncorrectPassword: return QCoreApplication::translate("flipx", "The password is incorrect.");
    case ErrorCode::UnsupportedSecurity: return QCoreApplication::translate("flipx", "This document uses an unsupported security handler.");
    case ErrorCode::OutOfRange: return QCoreApplication::translate("flipx", "The requested page does not exist.");
    case ErrorCode::RenderFailed: return QCoreApplication::translate("flipx", "The page could not be rendered.");
    case ErrorCode::Cancelled: return QCoreApplication::translate("flipx", "The operation was cancelled.");
    case ErrorCode::DatabaseError: return QCoreApplication::translate("flipx", "A database error occurred.");
    case ErrorCode::IoError: return QCoreApplication::translate("flipx", "A file system error occurred.");
    case ErrorCode::InvalidArgument: return QCoreApplication::translate("flipx", "Invalid argument.");
    case ErrorCode::Unknown: break;
    }
    return QCoreApplication::translate("flipx", "An unknown error occurred.");
}

} // namespace flipx
