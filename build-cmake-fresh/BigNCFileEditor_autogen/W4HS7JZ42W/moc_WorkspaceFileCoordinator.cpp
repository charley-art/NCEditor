/****************************************************************************
** Meta object code from reading C++ file 'WorkspaceFileCoordinator.h'
**
** Created by: The Qt Meta Object Compiler version 67 (Qt 5.15.1)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include <memory>
#include "../../../src/workspace/WorkspaceFileCoordinator.h"
#include <QtCore/qbytearray.h>
#include <QtCore/qmetatype.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'WorkspaceFileCoordinator.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 67
#error "This file was generated using the moc from 5.15.1. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

QT_BEGIN_MOC_NAMESPACE
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
struct qt_meta_stringdata_WorkspaceFileCoordinator_t {
    QByteArrayData data[11];
    char stringdata0[128];
};
#define QT_MOC_LITERAL(idx, ofs, len) \
    Q_STATIC_BYTE_ARRAY_DATA_HEADER_INITIALIZER_WITH_OFFSET(len, \
    qptrdiff(offsetof(qt_meta_stringdata_WorkspaceFileCoordinator_t, stringdata0) + ofs \
        - idx * sizeof(QByteArrayData)) \
    )
static const qt_meta_stringdata_WorkspaceFileCoordinator_t qt_meta_stringdata_WorkspaceFileCoordinator = {
    {
QT_MOC_LITERAL(0, 0, 24), // "WorkspaceFileCoordinator"
QT_MOC_LITERAL(1, 25, 12), // "loadProgress"
QT_MOC_LITERAL(2, 38, 0), // ""
QT_MOC_LITERAL(3, 39, 11), // "operationId"
QT_MOC_LITERAL(4, 51, 8), // "progress"
QT_MOC_LITERAL(5, 60, 12), // "saveProgress"
QT_MOC_LITERAL(6, 73, 12), // "loadFinished"
QT_MOC_LITERAL(7, 86, 10), // "LoadResult"
QT_MOC_LITERAL(8, 97, 6), // "result"
QT_MOC_LITERAL(9, 104, 12), // "saveFinished"
QT_MOC_LITERAL(10, 117, 10) // "SaveResult"

    },
    "WorkspaceFileCoordinator\0loadProgress\0"
    "\0operationId\0progress\0saveProgress\0"
    "loadFinished\0LoadResult\0result\0"
    "saveFinished\0SaveResult"
};
#undef QT_MOC_LITERAL

static const uint qt_meta_data_WorkspaceFileCoordinator[] = {

 // content:
       8,       // revision
       0,       // classname
       0,    0, // classinfo
       4,   14, // methods
       0,    0, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
       4,       // signalCount

 // signals: name, argc, parameters, tag, flags
       1,    2,   34,    2, 0x06 /* Public */,
       5,    2,   39,    2, 0x06 /* Public */,
       6,    2,   44,    2, 0x06 /* Public */,
       9,    2,   49,    2, 0x06 /* Public */,

 // signals: parameters
    QMetaType::Void, QMetaType::Int, QMetaType::QReal,    3,    4,
    QMetaType::Void, QMetaType::Int, QMetaType::QReal,    3,    4,
    QMetaType::Void, QMetaType::Int, 0x80000000 | 7,    3,    8,
    QMetaType::Void, QMetaType::Int, 0x80000000 | 10,    3,    8,

       0        // eod
};

void WorkspaceFileCoordinator::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    if (_c == QMetaObject::InvokeMetaMethod) {
        auto *_t = static_cast<WorkspaceFileCoordinator *>(_o);
        Q_UNUSED(_t)
        switch (_id) {
        case 0: _t->loadProgress((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< qreal(*)>(_a[2]))); break;
        case 1: _t->saveProgress((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< qreal(*)>(_a[2]))); break;
        case 2: _t->loadFinished((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const LoadResult(*)>(_a[2]))); break;
        case 3: _t->saveFinished((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const SaveResult(*)>(_a[2]))); break;
        default: ;
        }
    } else if (_c == QMetaObject::IndexOfMethod) {
        int *result = reinterpret_cast<int *>(_a[0]);
        {
            using _t = void (WorkspaceFileCoordinator::*)(int , qreal );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&WorkspaceFileCoordinator::loadProgress)) {
                *result = 0;
                return;
            }
        }
        {
            using _t = void (WorkspaceFileCoordinator::*)(int , qreal );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&WorkspaceFileCoordinator::saveProgress)) {
                *result = 1;
                return;
            }
        }
        {
            using _t = void (WorkspaceFileCoordinator::*)(int , const LoadResult & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&WorkspaceFileCoordinator::loadFinished)) {
                *result = 2;
                return;
            }
        }
        {
            using _t = void (WorkspaceFileCoordinator::*)(int , const SaveResult & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&WorkspaceFileCoordinator::saveFinished)) {
                *result = 3;
                return;
            }
        }
    }
}

QT_INIT_METAOBJECT const QMetaObject WorkspaceFileCoordinator::staticMetaObject = { {
    QMetaObject::SuperData::link<QObject::staticMetaObject>(),
    qt_meta_stringdata_WorkspaceFileCoordinator.data,
    qt_meta_data_WorkspaceFileCoordinator,
    qt_static_metacall,
    nullptr,
    nullptr
} };


const QMetaObject *WorkspaceFileCoordinator::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *WorkspaceFileCoordinator::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_meta_stringdata_WorkspaceFileCoordinator.stringdata0))
        return static_cast<void*>(this);
    return QObject::qt_metacast(_clname);
}

int WorkspaceFileCoordinator::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 4)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 4;
    } else if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 4)
            *reinterpret_cast<int*>(_a[0]) = -1;
        _id -= 4;
    }
    return _id;
}

// SIGNAL 0
void WorkspaceFileCoordinator::loadProgress(int _t1, qreal _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 0, _a);
}

// SIGNAL 1
void WorkspaceFileCoordinator::saveProgress(int _t1, qreal _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 1, _a);
}

// SIGNAL 2
void WorkspaceFileCoordinator::loadFinished(int _t1, const LoadResult & _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 2, _a);
}

// SIGNAL 3
void WorkspaceFileCoordinator::saveFinished(int _t1, const SaveResult & _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 3, _a);
}
QT_WARNING_POP
QT_END_MOC_NAMESPACE
