/****************************************************************************
** Meta object code from reading C++ file 'EditorWorkspace.h'
**
** Created by: The Qt Meta Object Compiler version 67 (Qt 5.15.1)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include <memory>
#include "../../src/workspace/EditorWorkspace.h"
#include <QtCore/qbytearray.h>
#include <QtCore/qmetatype.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'EditorWorkspace.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 67
#error "This file was generated using the moc from 5.15.1. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

QT_BEGIN_MOC_NAMESPACE
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
struct qt_meta_stringdata_EditorWorkspace_t {
    QByteArrayData data[40];
    char stringdata0[543];
};
#define QT_MOC_LITERAL(idx, ofs, len) \
    Q_STATIC_BYTE_ARRAY_DATA_HEADER_INITIALIZER_WITH_OFFSET(len, \
    qptrdiff(offsetof(qt_meta_stringdata_EditorWorkspace_t, stringdata0) + ofs \
        - idx * sizeof(QByteArrayData)) \
    )
static const qt_meta_stringdata_EditorWorkspace_t qt_meta_stringdata_EditorWorkspace = {
    {
QT_MOC_LITERAL(0, 0, 15), // "EditorWorkspace"
QT_MOC_LITERAL(1, 16, 19), // "sessionCountChanged"
QT_MOC_LITERAL(2, 36, 0), // ""
QT_MOC_LITERAL(3, 37, 18), // "activeIndexChanged"
QT_MOC_LITERAL(4, 56, 14), // "loadingChanged"
QT_MOC_LITERAL(5, 71, 14), // "ioStateChanged"
QT_MOC_LITERAL(6, 86, 14), // "enabledChanged"
QT_MOC_LITERAL(7, 101, 13), // "errorOccurred"
QT_MOC_LITERAL(8, 115, 7), // "message"
QT_MOC_LITERAL(9, 123, 26), // "closeConfirmationRequested"
QT_MOC_LITERAL(10, 150, 5), // "index"
QT_MOC_LITERAL(11, 156, 8), // "fileName"
QT_MOC_LITERAL(12, 165, 14), // "requiresSaveAs"
QT_MOC_LITERAL(13, 180, 8), // "openFile"
QT_MOC_LITERAL(14, 189, 8), // "filePath"
QT_MOC_LITERAL(15, 198, 17), // "createNewDocument"
QT_MOC_LITERAL(16, 216, 12), // "closeSession"
QT_MOC_LITERAL(17, 229, 22), // "discardAndCloseSession"
QT_MOC_LITERAL(18, 252, 19), // "saveAndCloseSession"
QT_MOC_LITERAL(19, 272, 21), // "saveSessionAsAndClose"
QT_MOC_LITERAL(20, 294, 11), // "saveSession"
QT_MOC_LITERAL(21, 306, 17), // "saveActiveSession"
QT_MOC_LITERAL(22, 324, 13), // "saveSessionAs"
QT_MOC_LITERAL(23, 338, 19), // "saveActiveSessionAs"
QT_MOC_LITERAL(24, 358, 18), // "cancelPendingLoads"
QT_MOC_LITERAL(25, 377, 9), // "sessionAt"
QT_MOC_LITERAL(26, 387, 12), // "sessionCount"
QT_MOC_LITERAL(27, 400, 11), // "activeIndex"
QT_MOC_LITERAL(28, 412, 13), // "activeSession"
QT_MOC_LITERAL(29, 426, 7), // "loading"
QT_MOC_LITERAL(30, 434, 7), // "enabled"
QT_MOC_LITERAL(31, 442, 10), // "ioProgress"
QT_MOC_LITERAL(32, 453, 8), // "ioStatus"
QT_MOC_LITERAL(33, 462, 16), // "canCancelLoading"
QT_MOC_LITERAL(34, 479, 4), // "Role"
QT_MOC_LITERAL(35, 484, 11), // "SessionRole"
QT_MOC_LITERAL(36, 496, 12), // "FileNameRole"
QT_MOC_LITERAL(37, 509, 12), // "FilePathRole"
QT_MOC_LITERAL(38, 522, 9), // "DirtyRole"
QT_MOC_LITERAL(39, 532, 10) // "ActiveRole"

    },
    "EditorWorkspace\0sessionCountChanged\0"
    "\0activeIndexChanged\0loadingChanged\0"
    "ioStateChanged\0enabledChanged\0"
    "errorOccurred\0message\0closeConfirmationRequested\0"
    "index\0fileName\0requiresSaveAs\0openFile\0"
    "filePath\0createNewDocument\0closeSession\0"
    "discardAndCloseSession\0saveAndCloseSession\0"
    "saveSessionAsAndClose\0saveSession\0"
    "saveActiveSession\0saveSessionAs\0"
    "saveActiveSessionAs\0cancelPendingLoads\0"
    "sessionAt\0sessionCount\0activeIndex\0"
    "activeSession\0loading\0enabled\0ioProgress\0"
    "ioStatus\0canCancelLoading\0Role\0"
    "SessionRole\0FileNameRole\0FilePathRole\0"
    "DirtyRole\0ActiveRole"
};
#undef QT_MOC_LITERAL

static const uint qt_meta_data_EditorWorkspace[] = {

 // content:
       8,       // revision
       0,       // classname
       0,    0, // classinfo
      19,   14, // methods
       8,  158, // properties
       1,  190, // enums/sets
       0,    0, // constructors
       0,       // flags
       7,       // signalCount

 // signals: name, argc, parameters, tag, flags
       1,    0,  109,    2, 0x06 /* Public */,
       3,    0,  110,    2, 0x06 /* Public */,
       4,    0,  111,    2, 0x06 /* Public */,
       5,    0,  112,    2, 0x06 /* Public */,
       6,    0,  113,    2, 0x06 /* Public */,
       7,    1,  114,    2, 0x06 /* Public */,
       9,    3,  117,    2, 0x06 /* Public */,

 // methods: name, argc, parameters, tag, flags
      13,    1,  124,    2, 0x02 /* Public */,
      15,    0,  127,    2, 0x02 /* Public */,
      16,    1,  128,    2, 0x02 /* Public */,
      17,    1,  131,    2, 0x02 /* Public */,
      18,    1,  134,    2, 0x02 /* Public */,
      19,    2,  137,    2, 0x02 /* Public */,
      20,    1,  142,    2, 0x02 /* Public */,
      21,    0,  145,    2, 0x02 /* Public */,
      22,    2,  146,    2, 0x02 /* Public */,
      23,    1,  151,    2, 0x02 /* Public */,
      24,    0,  154,    2, 0x02 /* Public */,
      25,    1,  155,    2, 0x02 /* Public */,

 // signals: parameters
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void, QMetaType::QString,    8,
    QMetaType::Void, QMetaType::Int, QMetaType::QString, QMetaType::Bool,   10,   11,   12,

 // methods: parameters
    QMetaType::Void, QMetaType::QString,   14,
    QMetaType::Void,
    QMetaType::Void, QMetaType::Int,   10,
    QMetaType::Void, QMetaType::Int,   10,
    QMetaType::Void, QMetaType::Int,   10,
    QMetaType::Void, QMetaType::Int, QMetaType::QString,   10,   14,
    QMetaType::Void, QMetaType::Int,   10,
    QMetaType::Void,
    QMetaType::Void, QMetaType::Int, QMetaType::QString,   10,   14,
    QMetaType::Void, QMetaType::QString,   14,
    QMetaType::Void,
    QMetaType::QObjectStar, QMetaType::Int,   10,

 // properties: name, type, flags
      26, QMetaType::Int, 0x00495001,
      27, QMetaType::Int, 0x00495103,
      28, QMetaType::QObjectStar, 0x00495001,
      29, QMetaType::Bool, 0x00495001,
      30, QMetaType::Bool, 0x00495001,
      31, QMetaType::QReal, 0x00495001,
      32, QMetaType::QString, 0x00495001,
      33, QMetaType::Bool, 0x00495001,

 // properties: notify_signal_id
       0,
       1,
       1,
       2,
       4,
       3,
       3,
       3,

 // enums: name, alias, flags, count, data
      34,   34, 0x0,    5,  195,

 // enum data: key, value
      35, uint(EditorWorkspace::SessionRole),
      36, uint(EditorWorkspace::FileNameRole),
      37, uint(EditorWorkspace::FilePathRole),
      38, uint(EditorWorkspace::DirtyRole),
      39, uint(EditorWorkspace::ActiveRole),

       0        // eod
};

void EditorWorkspace::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    if (_c == QMetaObject::InvokeMetaMethod) {
        auto *_t = static_cast<EditorWorkspace *>(_o);
        Q_UNUSED(_t)
        switch (_id) {
        case 0: _t->sessionCountChanged(); break;
        case 1: _t->activeIndexChanged(); break;
        case 2: _t->loadingChanged(); break;
        case 3: _t->ioStateChanged(); break;
        case 4: _t->enabledChanged(); break;
        case 5: _t->errorOccurred((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 6: _t->closeConfirmationRequested((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2])),(*reinterpret_cast< bool(*)>(_a[3]))); break;
        case 7: _t->openFile((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 8: _t->createNewDocument(); break;
        case 9: _t->closeSession((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 10: _t->discardAndCloseSession((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 11: _t->saveAndCloseSession((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 12: _t->saveSessionAsAndClose((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2]))); break;
        case 13: _t->saveSession((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 14: _t->saveActiveSession(); break;
        case 15: _t->saveSessionAs((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2]))); break;
        case 16: _t->saveActiveSessionAs((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 17: _t->cancelPendingLoads(); break;
        case 18: { QObject* _r = _t->sessionAt((*reinterpret_cast< int(*)>(_a[1])));
            if (_a[0]) *reinterpret_cast< QObject**>(_a[0]) = std::move(_r); }  break;
        default: ;
        }
    } else if (_c == QMetaObject::IndexOfMethod) {
        int *result = reinterpret_cast<int *>(_a[0]);
        {
            using _t = void (EditorWorkspace::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::sessionCountChanged)) {
                *result = 0;
                return;
            }
        }
        {
            using _t = void (EditorWorkspace::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::activeIndexChanged)) {
                *result = 1;
                return;
            }
        }
        {
            using _t = void (EditorWorkspace::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::loadingChanged)) {
                *result = 2;
                return;
            }
        }
        {
            using _t = void (EditorWorkspace::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::ioStateChanged)) {
                *result = 3;
                return;
            }
        }
        {
            using _t = void (EditorWorkspace::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::enabledChanged)) {
                *result = 4;
                return;
            }
        }
        {
            using _t = void (EditorWorkspace::*)(const QString & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::errorOccurred)) {
                *result = 5;
                return;
            }
        }
        {
            using _t = void (EditorWorkspace::*)(int , const QString & , bool );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::closeConfirmationRequested)) {
                *result = 6;
                return;
            }
        }
    }
#ifndef QT_NO_PROPERTIES
    else if (_c == QMetaObject::ReadProperty) {
        auto *_t = static_cast<EditorWorkspace *>(_o);
        Q_UNUSED(_t)
        void *_v = _a[0];
        switch (_id) {
        case 0: *reinterpret_cast< int*>(_v) = _t->sessionCount(); break;
        case 1: *reinterpret_cast< int*>(_v) = _t->activeIndex(); break;
        case 2: *reinterpret_cast< QObject**>(_v) = _t->activeSessionObject(); break;
        case 3: *reinterpret_cast< bool*>(_v) = _t->isLoading(); break;
        case 4: *reinterpret_cast< bool*>(_v) = _t->isEnabled(); break;
        case 5: *reinterpret_cast< qreal*>(_v) = _t->ioProgress(); break;
        case 6: *reinterpret_cast< QString*>(_v) = _t->ioStatus(); break;
        case 7: *reinterpret_cast< bool*>(_v) = _t->canCancelLoading(); break;
        default: break;
        }
    } else if (_c == QMetaObject::WriteProperty) {
        auto *_t = static_cast<EditorWorkspace *>(_o);
        Q_UNUSED(_t)
        void *_v = _a[0];
        switch (_id) {
        case 1: _t->setActiveIndex(*reinterpret_cast< int*>(_v)); break;
        default: break;
        }
    } else if (_c == QMetaObject::ResetProperty) {
    }
#endif // QT_NO_PROPERTIES
}

QT_INIT_METAOBJECT const QMetaObject EditorWorkspace::staticMetaObject = { {
    QMetaObject::SuperData::link<QAbstractListModel::staticMetaObject>(),
    qt_meta_stringdata_EditorWorkspace.data,
    qt_meta_data_EditorWorkspace,
    qt_static_metacall,
    nullptr,
    nullptr
} };


const QMetaObject *EditorWorkspace::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *EditorWorkspace::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_meta_stringdata_EditorWorkspace.stringdata0))
        return static_cast<void*>(this);
    return QAbstractListModel::qt_metacast(_clname);
}

int EditorWorkspace::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QAbstractListModel::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 19)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 19;
    } else if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 19)
            *reinterpret_cast<int*>(_a[0]) = -1;
        _id -= 19;
    }
#ifndef QT_NO_PROPERTIES
    else if (_c == QMetaObject::ReadProperty || _c == QMetaObject::WriteProperty
            || _c == QMetaObject::ResetProperty || _c == QMetaObject::RegisterPropertyMetaType) {
        qt_static_metacall(this, _c, _id, _a);
        _id -= 8;
    } else if (_c == QMetaObject::QueryPropertyDesignable) {
        _id -= 8;
    } else if (_c == QMetaObject::QueryPropertyScriptable) {
        _id -= 8;
    } else if (_c == QMetaObject::QueryPropertyStored) {
        _id -= 8;
    } else if (_c == QMetaObject::QueryPropertyEditable) {
        _id -= 8;
    } else if (_c == QMetaObject::QueryPropertyUser) {
        _id -= 8;
    }
#endif // QT_NO_PROPERTIES
    return _id;
}

// SIGNAL 0
void EditorWorkspace::sessionCountChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 0, nullptr);
}

// SIGNAL 1
void EditorWorkspace::activeIndexChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 1, nullptr);
}

// SIGNAL 2
void EditorWorkspace::loadingChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 2, nullptr);
}

// SIGNAL 3
void EditorWorkspace::ioStateChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 3, nullptr);
}

// SIGNAL 4
void EditorWorkspace::enabledChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 4, nullptr);
}

// SIGNAL 5
void EditorWorkspace::errorOccurred(const QString & _t1)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))) };
    QMetaObject::activate(this, &staticMetaObject, 5, _a);
}

// SIGNAL 6
void EditorWorkspace::closeConfirmationRequested(int _t1, const QString & _t2, bool _t3)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t3))) };
    QMetaObject::activate(this, &staticMetaObject, 6, _a);
}
QT_WARNING_POP
QT_END_MOC_NAMESPACE
