#include "infowindow.h"
#include "ui_infowindow.h"

InfoWindow::InfoWindow(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::InfoWindow)
{
    ui->setupUi(this);
    setFixedSize(570, 470);

    connect(ui->btnClose, &QPushButton::clicked, this, &InfoWindow::onCloseButtonClicked);
}

InfoWindow::~InfoWindow()
{
    delete ui;
}

void InfoWindow::onCloseButtonClicked()
{
    accept();
}