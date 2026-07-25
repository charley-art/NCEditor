/****************************************************************************
** Meta object code from reading C++ file 'EditorWorkspace.h'
**
** Created by: The Qt Meta Object Compiler version 67 (Qt 5.15.1)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include <memory>
#include "../../../src/workspace/EditorWorkspace.h"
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
    QByteArrayData data[41];
    char stringdata0[569];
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
QT_MOC_LITERAL(6, 86, 13), // "errorOccurred"
QT_MOC_LITERAL(7, 100, 7), // "message"
QT_MOC_LITERAL(8, 108, 26), // "closeConfirmationRequested"
QT_MOC_LITERAL(9, 135, 5), // "index"
QT_MOC_LITERAL(10, 141, 8), // "fileName"
QT_MOC_LITERAL(11, 150, 14), // "requiresSaveAs"
QT_MOC_LITERAL(12, 165, 17), // "closeAllCompleted"
QT_MOC_LITERAL(13, 183, 8), // "openFile"
QT_MOC_LITERAL(14, 192, 8), // "filePath"
QT_MOC_LITERAL(15, 201, 17), // "createNewDocument"
QT_MOC_LITERAL(16, 219, 12), // "closeSession"
QT_MOC_LITERAL(17, 232, 22), // "discardAndCloseSession"
QT_MOC_LITERAL(18, 255, 19), // "saveAndCloseSession"
QT_MOC_LITERAL(19, 275, 21), // "saveSessionAsAndClose"
QT_MOC_LITERAL(20, 297, 11), // "saveSession"
QT_MOC_LITERAL(21, 309, 17), // "saveActiveSession"
QT_MOC_LITERAL(22, 327, 13), // "saveSessionAs"
QT_MOC_LITERAL(23, 341, 19), // "saveActiveSessionAs"
QT_MOC_LITERAL(24, 361, 18), // "cancelPendingLoads"
QT_MOC_LITERAL(25, 380, 15), // "requestCloseAll"
QT_MOC_LITERAL(26, 396, 14), // "cancelCloseAll"
QT_MOC_LITERAL(27, 411, 9), // "sessionAt"
QT_MOC_LITERAL(28, 421, 12), // "sessionCount"
QT_MOC_LITERAL(29, 434, 11), // "activeIndex"
QT_MOC_LITERAL(30, 446, 13), // "activeSession"
QT_MOC_LITERAL(31, 460, 7), // "loading"
QT_MOC_LITERAL(32, 468, 10), // "ioProgress"
QT_MOC_LITERAL(33, 479, 8), // "ioStatus"
QT_MOC_LITERAL(34, 488, 16), // "canCancelLoading"
QT_MOC_LITERAL(35, 505, 4), // "Role"
QT_MOC_LITERAL(36, 510, 11), // "SessionRole"
QT_MOC_LITERAL(37, 522, 12), // "FileNameRole"
QT_MOC_LITERAL(38, 535, 12), // "FilePathRole"
QT_MOC_LITERAL(39, 548, 9), // "DirtyRole"
QT_MOC_LITERAL(40, 558, 10) // "ActiveRole"

    },
    "EditorWorkspace\0sessionCountChanged\0"
    "\0activeIndexChanged\0loadingChanged\0"
    "ioStateChanged\0errorOccurred\0message\0"
    "closeConfirmationRequested\0index\0"
    "fileName\0requiresSaveAs\0closeAllCompleted\0"
    "openFile\0filePath\0createNewDocument\0"
    "closeSession\0discardAndCloseSession\0"
    "saveAndCloseSession\0saveSessionAsAndClose\0"
    "saveSession\0saveActiveSession\0"
    "saveSessionAs\0saveActiveSessionAs\0"
    "cancelPendingLoads\0requestCloseAll\0"
    "cancelCloseAll\0sessionAt\0sessionCount\0"
    "activeIndex\0activeSession\0loading\0"
    "ioProgress\0ioStatus\0canCancelLoading\0"
    "Role\0SessionRole\0FileNameRole\0"
    "FilePathRole\0DirtyRole\0ActiveRole"
};
#undef QT_MOC_LITERAL

static const uint qt_meta_data_EditorWorkspace[] = {

 // content:
       8,       // revision
       0,       // classname
       0,    0, // classinfo
      21,   14, // methods
       7,  170, // properties
       1,  198, // enums/sets
       0,    0, // constructors
       0,       // flags
       7,       // signalCount

 // signals: name, argc, parameters, tag, flags
       1,    0,  119,    2, 0x06 /* Public */,
       3,    0,  120,    2, 0x06 /* Public */,
       4,    0,  121,    2, 0x06 /* Public */,
       5,    0,  122,    2, 0x06 /* Public */,
       6,    1,  123,    2, 0x06 /* Public */,
       8,    3,  126,    2, 0x06 /* Public */,
      12,    0,  133,    2, 0x06 /* Public */,

 // methods: name, argc, parameters, tag, flags
      13,    1,  134,    2, 0x02 /* Public */,
      15,    0,  137,    2, 0x02 /* Public */,
      16,    1,  138,    2, 0x02 /* Public */,
      17,    1,  141,    2, 0x02 /* Public */,
      18,    1,  144,    2, 0x02 /* Public */,
      19,    2,  147,    2, 0x02 /* Public */,
      20,    1,  152,    2, 0x02 /* Public */,
      21,    0,  155,    2, 0x02 /* Public */,
      22,    2,  156,    2, 0x02 /* Public */,
      23,    1,  161,    2, 0x02 /* Public */,
      24,    0,  164,    2, 0x02 /* Public */,
      25,    0,  165,    2, 0x02 /* Public */,
      26,    0,  166,    2, 0x02 /* Public */,
      27,    1,  167,    2, 0x02 /* Public */,

 // signals: parameters
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void, QMetaType::QString,    7,
    QMetaType::Void, QMetaType::Int, QMetaType::QString, QMetaType::Bool,    9,   10,   11,
    QMetaType::Void,

 // methods: parameters
    QMetaType::Void, QMetaType::QString,   14,
    QMetaType::Void,
    QMetaType::Void, QMetaType::Int,    9,
    QMetaType::Void, QMetaType::Int,    9,
    QMetaType::Void, QMetaType::Int,    9,
    QMetaType::Void, QMetaType::Int, QMetaType::QString,    9,   14,
    QMetaType::Void, QMetaType::Int,    9,
    QMetaType::Void,
    QMetaType::Void, QMetaType::Int, QMetaType::QString,    9,   14,
    QMetaType::Void, QMetaType::QString,   14,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::QObjectStar, QMetaType::Int,    9,

 // properties: name, type, flags
      28, QMetaType::Int, 0x00495001,
      29, QMetaType::Int, 0x00495103,
      30, QMetaType::QObjectStar, 0x00495001,
      31, QMetaType::Bool, 0x00495001,
      32, QMetaType::QReal, 0x00495001,
      33, QMetaType::QString, 0x00495001,
      34, QMetaType::Bool, 0x00495001,

 // properties: notify_signal_id
       0,
       1,
       1,
       2,
       3,
       3,
       3,

 // enums: name, alias, flags, count, data
      35,   35, 0x0,    5,  203,

 // enum data: key, value
      36, uint(EditorWorkspace::SessionRole),
      37, uint(EditorWorkspace::FileNameRole),
      38, uint(EditorWorkspace::FilePathRole),
      39, uint(EditorWorkspace::DirtyRole),
      40, uint(EditorWorkspace::ActiveRole),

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
        case 4: _t->errorOccurred((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 5: _t->closeConfirmationRequested((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2])),(*reinterpret_cast< bool(*)>(_a[3]))); break;
        case 6: _t->closeAllCompleted(); break;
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
        case 18: _t->requestCloseAll(); break;
        case 19: _t->cancelCloseAll(); break;
        case 20: { QObject* _r = _t->sessionAt((*reinterpret_cast< int(*)>(_a[1])));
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
            using _t = void (EditorWorkspace::*)(const QString & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::errorOccurred)) {
                *result = 4;
                return;
            }
        }
        {
            using _t = void (EditorWorkspace::*)(int , const QString & , bool );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::closeConfirmationRequested)) {
                *result = 5;
                return;
            }
        }
        {
            using _t = void (EditorWorkspace::*)();
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&EditorWorkspace::closeAllCompleted)) {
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
        case 4: *reinterpret_cast< qreal*>(_v) = _t->ioProgress(); break;
        case 5: *reinterpret_cast< QString*>(_v) = _t->ioStatus(); break;
        case 6: *reinterpret_cast< bool*>(_v) = _t->canCancelLoading(); break;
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
        if (_id < 21)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 21;
    } else if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 21)
            *reinterpret_cast<int*>(_a[0]) = -1;
        _id -= 21;
    }
#ifndef QT_NO_PROPERTIES
    else if (_c == QMetaObject::ReadProperty || _c == QMetaObject::WriteProperty
            || _c == QMetaObject::ResetProperty || _c == QMetaObject::RegisterPropertyMetaType) {
        qt_static_metacall(this, _c, _id, _a);
        _id -= 7;
    } else if (_c == QMetaObject::QueryPropertyDesignable) {
        _id -= 7;
    } else if (_c == QMetaObject::QueryPropertyScriptable) {
        _id -= 7;
    } else if (_c == QMetaObject::QueryPropertyStored) {
        _id -= 7;
    } else if (_c == QMetaObject::QueryPropertyEditable) {
        _id -= 7;
    } else if (_c == QMetaObject::QueryPropertyUser) {
        _id -= 7;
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
void EditorWorkspace::errorOccurred(const QString & _t1)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))) };
    QMetaObject::activate(this, &staticMetaObject, 4, _a);
}

// SIGNAL 5
void EditorWorkspace::closeConfirmationRequested(int _t1, const QString & _t2, bool _t3)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t3))) };
    QMetaObject::activate(this, &staticMetaObject, 5, _a);
}

// SIGNAL 6
void EditorWorkspace::closeAllCompleted()
{
    QMetaObject::activate(this, &staticMetaObject, 6, nullptr);
}
QT_WARNING_POP
QT_END_MOC_NAMESPACE
