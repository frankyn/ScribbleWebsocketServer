DROP TABLE IF EXISTS `apps`;
CREATE TABLE `apps` (
  `id`      int(4) NOT NULL AUTO_INCREMENT,
  `name`    varchar(24),
  `channel` varchar(24),
  `script`  text,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB AUTO_INCREMENT=490 DEFAULT CHARSET=latin1;

LOCK TABLES `apps` WRITE;
/*Sample Data*/
/*!40000 ALTER TABLE `apps` DISABLE KEYS */;
INSERT INTO `apps` VALUES (4,'ScribbleChat','scribblechat_channel','function init()\nend\n\nfunction onBeat()\n    return ""\nend\n\nfunction onMessage(uid, msg)\n    broadcast(uid, msg)\n    return ""\nend\n\nfunction onConnect(uid)\n    return ""\nend\n\nfunction onDisconnect(uid)\n    broadcast(uid, "User disconnected")\n    return ""\nend\n');
/*!40000 ALTER TABLE `apps` ENABLE KEYS */;
UNLOCK TABLES;
