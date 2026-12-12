// The connected phone at the foot of the sidebar, so it shows on every page: a picture of the model,
// its name, model number, OS version and address. The pictures are in resources/devices.
#pragma once

#include "bb.h"
#include "installtab.h" // StatusDot

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPixmap>
#include <QVBoxLayout>

struct PhoneModel {
    const char *code;    // how the model number starts: SQC100 for SQC100-1
    const char *name;
    const char *picture; // file under :/devices, or nullptr for none
};

// A longer code comes before the shorter one it starts with: the Silver Edition is a Passport variant
inline constexpr PhoneModel phoneModels[] = {
    {"SQW100-4", "BlackBerry Passport Silver Edition", "passport-se.png"},
    {"SQW100", "BlackBerry Passport", "passport.png"},
    {"SQC100", "BlackBerry Classic", "classic.png"},
    {"SQN100", "BlackBerry Q10", "q10.png"},
    {"STR100", "BlackBerry Leap", "leap.png"},
    {"STA100", "BlackBerry Z30", "z30.png"},
    {"STL100", "BlackBerry Z10", "z10.png"},
    {"SQR100", "BlackBerry Q5", "q5.png"},
    {"STJ100", "BlackBerry Z3", "z3.png"},
    {"STK100", "Porsche Design P'9982", "p9982.png"},
    {"SQK100", "Porsche Design P'9983", "p9983.png"},
};

inline const PhoneModel *phoneModel(const QString &model)
{
    for (const PhoneModel &m : phoneModels) {
        if (model.startsWith(QLatin1String(m.code), Qt::CaseInsensitive))
            return &m;
    }
    return nullptr;
}

class DevicePanel : public QWidget {
public:
    explicit DevicePanel(QWidget *parent = nullptr) : QWidget(parent)
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 8, 18, 14);
        layout->setSpacing(2);
        m_picture = new QLabel;
        m_picture->setAlignment(Qt::AlignCenter);
        m_dot = new StatusDot;
        m_name = new QLabel;
        QFont bold = m_name->font();
        bold.setBold(true);
        m_name->setFont(bold);
        m_detail = new QLabel;
        QFont small = m_detail->font();
        small.setPointSizeF(small.pointSizeF() * 0.85);
        m_detail->setFont(small);
        m_detail->setForegroundRole(QPalette::PlaceholderText);
        for (QLabel *label : {m_name, m_detail}) {
            label->setWordWrap(true);
            label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        }
        auto *nameRow = new QHBoxLayout;
        nameRow->setSpacing(6);
        nameRow->addWidget(m_dot);
        nameRow->addWidget(m_name, 1);
        layout->addWidget(m_picture);
        layout->addSpacing(16);
        layout->addLayout(nameRow);
        layout->addWidget(m_detail);
        setDevice(nullptr);
    }

    void setDevice(const bb::DeviceInfo *d)
    {
        const PhoneModel *m = d ? phoneModel(d->model) : nullptr;
        QPixmap picture;
        if (m && m->picture && picture.load(QStringLiteral(":/devices/") + QLatin1String(m->picture))) {
            const qreal ratio = devicePixelRatioF();
            picture = picture.scaledToHeight(qRound(120 * ratio), Qt::SmoothTransformation);
            picture.setDevicePixelRatio(ratio);
        }
        m_picture->setPixmap(picture);
        m_picture->setVisible(!picture.isNull());
        m_dot->setOn(d != nullptr);
        m_name->setText(!d ? tr("No phone connected") : m ? QString::fromLatin1(m->name) : d->model);
        QStringList lines;
        if (d) {
            if (m)
                lines << d->model;
            if (!d->os.isEmpty())
                lines << tr("OS %1").arg(d->os);
            const auto size = [](qint64 n) { return QLocale().formattedDataSize(n, 1, QLocale::DataSizeSIFormat); };
            if (d->flashSize > 0 && d->freeSpace >= 0)
                lines << tr("%1 of %2 used").arg(size(d->flashSize - d->freeSpace), size(d->flashSize));
            else if (d->flashSize > 0)
                lines << tr("%1 storage").arg(size(d->flashSize));
            else if (d->freeSpace >= 0)
                lines << tr("%1 free").arg(size(d->freeSpace));
            lines << d->ip;
            if (!d->setupDone)
                lines << tr("Finish setup on the phone first");
        }
        m_detail->setText(lines.join(u'\n'));
        m_detail->setVisible(d != nullptr);
    }

private:
    QLabel *m_picture;
    StatusDot *m_dot;
    QLabel *m_name;
    QLabel *m_detail;
};
