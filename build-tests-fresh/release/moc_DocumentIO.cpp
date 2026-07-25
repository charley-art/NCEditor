/****************************************************************************
** Meta object code from reading C++ file 'DocumentIO.h'
**
** Created by: The Qt Meta Object Compiler version 67 (Qt 5.15.1)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include <memory>
#include "../../src/io/DocumentIO.h"
#include <QtCore/qbytearray.h>
#include <QtCore/qmetatype.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'DocumentIO.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 67
#error "This file was generated using the moc from 5.15.1. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

QT_BEGIN_MOC_NAMESPACE
QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
struct qt_meta_stringdata_DocumentIO_t {
    QByteArrayData data[16];
    char stringdata0[211];
};
#define QT_MOC_LITERAL(idx, ofs, len) \
    Q_STATIC_BYTE_ARRAY_DATA_HEADER_INITIALIZER_WITH_OFFSET(len, \
    qptrdiff(offsetof(qt_meta_stringdata_DocumentIO_t, stringdata0) + ofs \
        - idx * sizeof(QByteArrayData)) \
    )
static const qt_meta_stringdata_DocumentIO_t qt_meta_stringdata_DocumentIO = {
    {
QT_MOC_LITERAL(0, 0, 10), // "DocumentIO"
QT_MOC_LITERAL(1, 11, 12), // "loadFinished"
QT_MOC_LITERAL(2, 24, 0), // ""
QT_MOC_LITERAL(3, 25, 10), // "LoadResult"
QT_MOC_LITERAL(4, 36, 6), // "result"
QT_MOC_LITERAL(5, 43, 12), // "saveFinished"
QT_MOC_LITERAL(6, 56, 10), // "SaveResult"
QT_MOC_LITERAL(7, 67, 12), // "loadProgress"
QT_MOC_LITERAL(8, 80, 8), // "filePath"
QT_MOC_LITERAL(9, 89, 8), // "progress"
QT_MOC_LITERAL(10, 98, 12), // "saveProgress"
QT_MOC_LITERAL(11, 111, 21), // "loadOperationFinished"
QT_MOC_LITERAL(12, 133, 11), // "operationId"
QT_MOC_LITERAL(13, 145, 21), // "saveOperationFinished"
QT_MOC_LITERAL(14, 167, 21), // "loadOperationProgress"
QT_MOC_LITERAL(15, 189, 21) // "saveOperationProgress"

    },
    "DocumentIO\0loadFinished\0\0LoadResult\0"
    "result\0saveFinished\0SaveResult\0"
    "loadProgress\0filePath\0progress\0"
    "saveProgress\0loadOperationFinished\0"
    "operationId\0saveOperationFinished\0"
    "loadOperationProgress\0saveOperationProgress"
};
#undef QT_MOC_LITERAL

static const uint qt_meta_data_DocumentIO[] = {

 // content:
       8,       // revision
       0,       // classname
       0,    0, // classinfo
       8,   14, // methods
       0,    0, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
       8,       // signalCount

 // signals: name, argc, parameters, tag, flags
       1,    1,   54,    2, 0x06 /* Public */,
       5,    1,   57,    2, 0x06 /* Public */,
       7,    2,   60,    2, 0x06 /* Public */,
      10,    2,   65,    2, 0x06 /* Public */,
      11,    2,   70,    2, 0x06 /* Public */,
      13,    2,   75,    2, 0x06 /* Public */,
      14,    2,   80,    2, 0x06 /* Public */,
      15,    2,   85,    2, 0x06 /* Public */,

 // signals: parameters
    QMetaType::Void, 0x80000000 | 3,    4,
    QMetaType::Void, 0x80000000 | 6,    4,
    QMetaType::Void, QMetaType::QString, QMetaType::QReal,    8,    9,
    QMetaType::Void, QMetaType::QString, QMetaType::QReal,    8,    9,
    QMetaType::Void, QMetaType::Int, 0x80000000 | 3,   12,    4,
    QMetaType::Void, QMetaType::Int, 0x80000000 | 6,   12,    4,
    QMetaType::Void, QMetaType::Int, QMetaType::QReal,   12,    9,
    QMetaType::Void, QMetaType::Int, QMetaType::QReal,   12,    9,

       0        // eod
};

void DocumentIO::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    if (_c == QMetaObject::InvokeMetaMethod) {
        auto *_t = static_cast<DocumentIO *>(_o);
        Q_UNUSED(_t)
        switch (_id) {
        case 0: _t->loadFinished((*reinterpret_cast< const LoadResult(*)>(_a[1]))); break;
        case 1: _t->saveFinished((*reinterpret_cast< const SaveResult(*)>(_a[1]))); break;
        case 2: _t->loadProgress((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< qreal(*)>(_a[2]))); break;
        case 3: _t->saveProgress((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< qreal(*)>(_a[2]))); break;
        case 4: _t->loadOperationFinished((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const LoadResult(*)>(_a[2]))); break;
        case 5: _t->saveOperationFinished((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const SaveResult(*)>(_a[2]))); break;
        case 6: _t->loadOperationProgress((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< qreal(*)>(_a[2]))); break;
        case 7: _t->saveOperationProgress((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< qreal(*)>(_a[2]))); break;
        default: ;
        }
    } else if (_c == QMetaObject::IndexOfMethod) {
        int *result = reinterpret_cast<int *>(_a[0]);
        {
            using _t = void (DocumentIO::*)(const LoadResult & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&DocumentIO::loadFinished)) {
                *result = 0;
                return;
            }
        }
        {
            using _t = void (DocumentIO::*)(const SaveResult & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&DocumentIO::saveFinished)) {
                *result = 1;
                return;
            }
        }
        {
            using _t = void (DocumentIO::*)(const QString & , qreal );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&DocumentIO::loadProgress)) {
                *result = 2;
                return;
            }
        }
        {
            using _t = void (DocumentIO::*)(const QString & , qreal );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&DocumentIO::saveProgress)) {
                *result = 3;
                return;
            }
        }
        {
            using _t = void (DocumentIO::*)(int , const LoadResult & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&DocumentIO::loadOperationFinished)) {
                *result = 4;
                return;
            }
        }
        {
            using _t = void (DocumentIO::*)(int , const SaveResult & );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&DocumentIO::saveOperationFinished)) {
                *result = 5;
                return;
            }
        }
        {
            using _t = void (DocumentIO::*)(int , qreal );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&DocumentIO::loadOperationProgress)) {
                *result = 6;
                return;
            }
        }
        {
            using _t = void (DocumentIO::*)(int , qreal );
            if (*reinterpret_cast<_t *>(_a[1]) == static_cast<_t>(&DocumentIO::saveOperationProgress)) {
                *result = 7;
                return;
            }
        }
    }
}

QT_INIT_METAOBJECT const QMetaObject DocumentIO::staticMetaObject = { {
    QMetaObject::SuperData::link<QObject::staticMetaObject>(),
    qt_meta_stringdata_DocumentIO.data,
    qt_meta_data_DocumentIO,
    qt_static_metacall,
    nullptr,
    nullptr
} };


const QMetaObject *DocumentIO::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *DocumentIO::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_meta_stringdata_DocumentIO.stringdata0))
        return static_cast<void*>(this);
    return QObject::qt_metacast(_clname);
}

int DocumentIO::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 8)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 8;
    } else if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 8)
            *reinterpret_cast<int*>(_a[0]) = -1;
        _id -= 8;
    }
    return _id;
}

// SIGNAL 0
void DocumentIO::loadFinished(const LoadResult & _t1)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))) };
    QMetaObject::activate(this, &staticMetaObject, 0, _a);
}

// SIGNAL 1
void DocumentIO::saveFinished(const SaveResult & _t1)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))) };
    QMetaObject::activate(this, &staticMetaObject, 1, _a);
}

// SIGNAL 2
void DocumentIO::loadProgress(const QString & _t1, qreal _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 2, _a);
}

// SIGNAL 3
void DocumentIO::saveProgress(const QString & _t1, qreal _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 3, _a);
}

// SIGNAL 4
void DocumentIO::loadOperationFinished(int _t1, const LoadResult & _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 4, _a);
}

// SIGNAL 5
void DocumentIO::saveOperationFinished(int _t1, const SaveResult & _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 5, _a);
}

// SIGNAL 6
void DocumentIO::loadOperationProgress(int _t1, qreal _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 6, _a);
}

// SIGNAL 7
void DocumentIO::saveOperationProgress(int _t1, qreal _t2)
{
    void *_a[] = { nullptr, const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t1))), const_cast<void*>(reinterpret_cast<const void*>(std::addressof(_t2))) };
    QMetaObject::activate(this, &staticMetaObject, 7, _a);
}
QT_WARNING_POP
QT_END_MOC_NAMESPACE
