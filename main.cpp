#include "AppLogic.hpp"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <exception>

namespace {

void showError(QWidget *parent, const QString &message) {
    QMessageBox::critical(parent, QObject::tr("Ошибка"), message);
}

QString openFile(QWidget *parent, const QString &filter) {
    const QString fileName = QFileDialog::getOpenFileName(parent, QObject::tr("Открыть файл"), QString(), filter);
    if (fileName.isEmpty()) {
        return {};
    }
    if (!app_logic::isSupportedInputFileName(fileName.toStdString())) {
        showError(parent, QObject::tr("Неподдерживаемое расширение входного файла. Допустимы: .py, .cpp, .h, .hpp."));
        return {};
    }
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        showError(parent, QObject::tr("Не удалось открыть файл: %1").arg(file.errorString()));
        return {};
    }
    const QByteArray data = file.readAll();
    return QString::fromUtf8(data);
}

bool saveFile(QWidget *parent, const QString &filter, app_logic::Language language, const QString &content) {
    const QString fileName = QFileDialog::getSaveFileName(parent, QObject::tr("Сохранить файл"), QString(), filter);
    if (fileName.isEmpty()) {
        return false;
    }
    if (!app_logic::isSupportedOutputFileName(language, fileName.toStdString())) {
        showError(parent, QObject::tr("Неподдерживаемое расширение выходного файла для выбранного языка."));
        return false;
    }
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        showError(parent, QObject::tr("Не удалось сохранить файл: %1").arg(file.errorString()));
        return false;
    }
    file.write(content.toUtf8());
    file.close();
    return true;
}

QString filterForLanguage(const QString &lang) {
    if (lang == "Python") {
        return QObject::tr("Python (*.py)");
    }
    if (lang == "C++") {
        return QObject::tr("C++ (*.cpp *.h *.hpp)");
    }
    return QObject::tr("All files (*.*)");
}

QFrame *makeCard(QWidget *parent) {
    auto *card = new QFrame(parent);
    card->setObjectName("card");
    card->setFrameShape(QFrame::NoFrame);
    return card;
}

} // анонимное пространство имён

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QWidget window;
    window.setWindowTitle(QObject::tr("Python ⇄ C++ Транслятор"));

    window.setStyleSheet(R"(
        QWidget { background: #1e1e1e; color: #eaeaea; font-size: 14px; }
        QLabel#title { color: #cfcfcf; font-size: 12px; }
        QComboBox {
            background: #252526;
            border: 1px solid #3a3a3a;
            border-radius: 10px;
            padding: 10px 36px 10px 14px;
            min-height: 22px;
        }
        QComboBox::drop-down { border: 0px; width: 28px; }
        QComboBox::down-arrow { image: none; border: 0px; }
        QToolButton#swap {
            background: transparent;
            border: 1px solid #3a3a3a;
            border-radius: 10px;
            padding: 8px 12px;
            min-width: 44px;
            color: #cfcfcf;
        }
        QToolButton#swap:hover { background: #2a2a2a; }
        QFrame#card {
            background: #2b2b2b;
            border: 1px solid #3a3a3a;
            border-radius: 14px;
        }
        QTextEdit {
            background: transparent;
            border: 0px;
            padding: 14px;
            font-size: 18px;
        }
        QPushButton {
            background: #2a2a2a;
            border: 1px solid #3a3a3a;
            border-radius: 10px;
            padding: 10px 14px;
        }
        QPushButton:hover { background: #333333; }
        QPushButton:pressed { background: #252525; }
        QPushButton#primary { background: #345a8a; border-color: #3f6aa0; }
        QPushButton#primary:hover { background: #3b67a0; }
    )");

    auto *layout = new QVBoxLayout(&window);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(12);

    auto *leftLang = new QComboBox();
    leftLang->addItem("Python");
    leftLang->addItem("C++");
    leftLang->setCurrentText("Python");

    auto *rightLang = new QComboBox();
    rightLang->addItem("Python");
    rightLang->addItem("C++");
    rightLang->setCurrentText("C++");

    auto *swap = new QToolButton();
    swap->setObjectName("swap");
    swap->setText("↔");
    swap->setToolTip(QObject::tr("Поменять языки местами"));

    topRow->addWidget(leftLang, 1);
    topRow->addWidget(swap, 0, Qt::AlignVCenter);
    topRow->addWidget(rightLang, 1);
    layout->addLayout(topRow);

    auto *cardsRow = new QHBoxLayout();
    cardsRow->setSpacing(12);

    auto *leftCard = makeCard(&window);
    auto *rightCard = makeCard(&window);

    auto *leftCardLayout = new QVBoxLayout(leftCard);
    leftCardLayout->setContentsMargins(0, 0, 0, 0);
    leftCardLayout->setSpacing(0);

    auto *rightCardLayout = new QVBoxLayout(rightCard);
    rightCardLayout->setContentsMargins(0, 0, 0, 0);
    rightCardLayout->setSpacing(0);

    auto *leftTitle = new QLabel(QObject::tr("Введите текст"));
    leftTitle->setObjectName("title");
    leftTitle->setContentsMargins(14, 10, 14, 0);

    auto *rightTitle = new QLabel(QObject::tr("Перевод"));
    rightTitle->setObjectName("title");
    rightTitle->setContentsMargins(14, 10, 14, 0);

    auto *leftEdit = new QTextEdit();
    leftEdit->setPlaceholderText(QObject::tr("Введите текст"));

    auto *rightEdit = new QTextEdit();
    rightEdit->setReadOnly(true);
    rightEdit->setPlaceholderText(QObject::tr("Перевод"));

    leftCardLayout->addWidget(leftTitle);
    leftCardLayout->addWidget(leftEdit, 1);

    rightCardLayout->addWidget(rightTitle);
    rightCardLayout->addWidget(rightEdit, 1);

    cardsRow->addWidget(leftCard, 1);
    cardsRow->addWidget(rightCard, 1);
    layout->addLayout(cardsRow, 1);

    auto *buttonsRow = new QHBoxLayout();
    buttonsRow->setSpacing(12);

    auto *openBtn = new QPushButton(QObject::tr("Открыть файл"));
    auto *saveLeftBtn = new QPushButton(QObject::tr("Сохранить (лево)"));
    auto *saveRightBtn = new QPushButton(QObject::tr("Сохранить (право)"));
    auto *translate = new QPushButton(QObject::tr("Перевести"));
    translate->setObjectName("primary");

    buttonsRow->addWidget(openBtn, 0);
    buttonsRow->addWidget(saveLeftBtn, 0);
    buttonsRow->addWidget(saveRightBtn, 0);
    buttonsRow->addStretch(1);
    buttonsRow->addWidget(translate, 0);
    layout->addLayout(buttonsRow);

    auto updateLabels = [&]() {
        leftTitle->setText(QObject::tr("Введите текст (%1)").arg(leftLang->currentText()));
        rightTitle->setText(QObject::tr("Перевод (%1)").arg(rightLang->currentText()));
    };
    updateLabels();

    QObject::connect(leftLang, &QComboBox::currentTextChanged, [&]() { updateLabels(); });
    QObject::connect(rightLang, &QComboBox::currentTextChanged, [&]() { updateLabels(); });

    QObject::connect(swap, &QToolButton::clicked, [&]() {
        try {
            app_logic::AppState state;
            state.leftLanguage = app_logic::languageFromUiText(leftLang->currentText().toStdString());
            state.rightLanguage = app_logic::languageFromUiText(rightLang->currentText().toStdString());
            state.leftText = leftEdit->toPlainText().toStdString();
            state.rightText = rightEdit->toPlainText().toStdString();

            app_logic::swapLikeTranslator(state);

            leftLang->setCurrentText(QString::fromStdString(app_logic::uiTextFromLanguage(state.leftLanguage)));
            rightLang->setCurrentText(QString::fromStdString(app_logic::uiTextFromLanguage(state.rightLanguage)));
            leftEdit->setPlainText(QString::fromStdString(state.leftText));
            rightEdit->setPlainText(QString::fromStdString(state.rightText));
            updateLabels();
        } catch (const std::exception &ex) {
            showError(&window, QObject::tr("Ошибка: %1").arg(ex.what()));
        }
    });

    QObject::connect(openBtn, &QPushButton::clicked, [&]() {
        const QString content = openFile(&window, filterForLanguage(leftLang->currentText()));
        if (!content.isNull()) {
            leftEdit->setPlainText(content);
        }
    });

    QObject::connect(saveLeftBtn, &QPushButton::clicked, [&]() {
        try {
            const auto language = app_logic::languageFromUiText(leftLang->currentText().toStdString());
            saveFile(&window, filterForLanguage(leftLang->currentText()), language, leftEdit->toPlainText());
        } catch (const std::exception &ex) {
            showError(&window, QObject::tr("Ошибка сохранения: %1").arg(ex.what()));
        }
    });

    QObject::connect(saveRightBtn, &QPushButton::clicked, [&]() {
        try {
            const auto language = app_logic::languageFromUiText(rightLang->currentText().toStdString());
            saveFile(&window, filterForLanguage(rightLang->currentText()), language, rightEdit->toPlainText());
        } catch (const std::exception &ex) {
            showError(&window, QObject::tr("Ошибка сохранения: %1").arg(ex.what()));
        }
    });

    QObject::connect(translate, &QPushButton::clicked, [&]() {
        try {
            const auto from = app_logic::languageFromUiText(leftLang->currentText().toStdString());
            const auto to = app_logic::languageFromUiText(rightLang->currentText().toStdString());
            const auto result = app_logic::translate(from, to, leftEdit->toPlainText().toStdString());
            rightEdit->setPlainText(QString::fromStdString(result));
        } catch (const std::exception &ex) {
            showError(&window, QObject::tr("Ошибка трансляции: %1").arg(ex.what()));
        }
    });

    window.resize(1100, 620);
    window.show();

    return app.exec();
}
